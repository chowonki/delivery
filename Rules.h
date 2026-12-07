#pragma once
// 탁송체크 조회 규칙 — WorkTool dispatch.js를 그대로 옮겼어요.

namespace Delivery {

using namespace System;
using namespace System::Collections::Generic;
using namespace System::Globalization;
using namespace System::Text;
using namespace System::Text::RegularExpressions;

public ref class Record {
public:
    String^ Plate; String^ Vendor; String^ State;
    bool HasCost; double Cost; String^ RawCost;
    String^ Schedule; String^ FeeRaw; bool HasFee; double Fee;
    String^ CarrierFlag; String^ Origin; String^ DispatchDate;
    String^ File; String^ SheetName; int Row;
};

public ref class Candidate {
public:
    int Id; String^ Text; double Number; String^ Vendor; String^ Source; String^ State;
};

public ref class VendorFile {
public:
    String^ Name; String^ Path;
    List<Record^>^ Records; List<String^>^ Sheets; List<String^>^ Warnings;
    int Ignored;
    VendorFile() : Records(gcnew List<Record^>()), Sheets(gcnew List<String^>()), Warnings(gcnew List<String^>()), Ignored(0) {}
};

public ref class Vehicle {
public:
    int Id; String^ Plate; String^ Date; String^ Raw;
};

public ref class ParsedInput {
public:
    List<Vehicle^>^ Vehicles; List<String^>^ Invalid; int Duplicates;
};

public ref class Result {
public:
    // 입력
    int Id; String^ Plate; String^ Date; String^ Raw;
    // 기록에서 만든 칸
    String^ Status; String^ RawState; bool HasAmount; double Amount; String^ Meaning;
    String^ Vendor; String^ DispatchDate; String^ Origin; bool Jeju; bool Carrier;
    String^ CarrierFlag; String^ CarrierType; bool CInquiry; String^ Sources;
    // 일정·비용
    String^ Schedule; int SelectedScheduleId; List<Candidate^>^ ScheduleCandidates; bool ScheduleConflict;
    bool HasFee; double Fee; bool HasVat; double Vat; int SelectedFeeId; List<Candidate^>^ FeeCandidates; bool FeeConflict;
    bool InputDuplicate; int MatchedCount; List<Record^>^ Records;
    bool ScheduleFromInput; bool ScheduleMismatch;
    // 슬랙봇 답변
    bool SlackReviewed; bool SlackPending; bool HasSlackAmount; double SlackAmount;
    // 화면용 표시
    bool Copied; bool Done;

    Result() : SelectedScheduleId(-1), SelectedFeeId(-1) {}

    void CopyViewFrom(Result^ v) {
        Status = v->Status; RawState = v->RawState; HasAmount = v->HasAmount; Amount = v->Amount; Meaning = v->Meaning;
        Vendor = v->Vendor; DispatchDate = v->DispatchDate; Origin = v->Origin; Jeju = v->Jeju; Carrier = v->Carrier;
        CarrierFlag = v->CarrierFlag; CarrierType = v->CarrierType; CInquiry = v->CInquiry; Sources = v->Sources;
    }
};

public ref class SlackOutcome {
public:
    int Applied; List<String^>^ Issues;
};

public ref class Rules abstract sealed {
public:
    static Regex^ PlateRe;
    static Regex^ DayRe;
    static Rules() {
        PlateRe = gcnew Regex(L"^(?:[가-힣]{2})?\\d{2,3}[가-힣]\\d{4}$");
        DayRe = gcnew Regex(L"^\\d{4}-\\d{2}-\\d{2}$");
    }

    ref class RankComparer {
        array<String^>^ keys;
    public:
        RankComparer(array<String^>^ k) : keys(k) {}
        int Compare(int a, int b) {
            int d = String::CompareOrdinal(keys[b], keys[a]);
            return d != 0 ? d : b - a;
        }
    };

    // ── 기본 ──
    static String^ Clean(Object^ v) {
        if (v == nullptr) return L"";
        return v->ToString()->Normalize(NormalizationForm::FormC)->Trim();
    }
    static String^ Str(array<String^>^ row, int i) {
        return row != nullptr && i >= 0 && i < row->Length && row[i] != nullptr ? row[i] : L"";
    }
    static double JsRound(double x) { return Math::Floor(x + 0.5); }
    static double Round10(double n) { return Math::Sign(n) * JsRound((Math::Abs(n) + 2.220446049250313e-16) / 10) * 10; }
    static double Vat(double fee) { return JsRound(fee * 10 / 100); }

    static String^ Plate(String^ value) {
        String^ s = Regex::Replace((value == nullptr ? L"" : value)->Normalize(NormalizationForm::FormC), L"[\\s\\u200b\\ufeff]", L"");
        Match^ m = Regex::Match(s, L"^([가-힣]{2})?(\\d{2,3})(.*)$");
        if (!m->Success) return s;
        String^ rest = m->Groups[3]->Value;
        String^ ls = L"ㄱㄲㄴㄷㄸㄹㅁㅂㅃㅅㅆㅇㅈㅉㅊㅋㅌㅍㅎ";
        String^ vs = L"ㅏㅐㅑㅒㅓㅔㅕㅖㅗㅘㅙㅚㅛㅜㅝㅞㅟㅠㅡㅢㅣ";
        String^ ts = L"ㄱㄲㄳㄴㄵㄶㄷㄹㄺㄻㄼㄽㄾㄿㅀㅁㅂㅄㅅㅆㅇㅈㅊㅋㅌㅍㅎ";
        if (rest->Length < 2) return s;
        int l = ls->IndexOf(rest[0]), v = vs->IndexOf(rest[1]);
        if (l < 0 || v < 0) return s;
        int t = rest->Length > 2 ? ts->IndexOf(rest[2]) : -1;
        int used = t >= 0 ? 3 : 2;
        t = t >= 0 ? t + 1 : 0;
        wchar_t syllable = (wchar_t)(44032 + l * 588 + v * 28 + t);
        return m->Groups[1]->Value + m->Groups[2]->Value + gcnew String(syllable, 1) + rest->Substring(used);
    }
    static bool Valid(String^ p) { return PlateRe->IsMatch(Plate(p)); }

    static ParsedInput^ ParseInput(String^ text) {
        ParsedInput^ r = gcnew ParsedInput();
        r->Vehicles = gcnew List<Vehicle^>();
        r->Invalid = gcnew List<String^>();
        HashSet<String^>^ seen = gcnew HashSet<String^>();
        for each (String^ raw in Regex::Split(text == nullptr ? L"" : text, L"\\r\\n|[\\r\\n\\u2028\\u2029]")) {
            String^ s = Regex::Replace(raw->Trim()->Normalize(NormalizationForm::FormC), L"[–‑−]", L"-");
            if (!s->Length || s->StartsWith(L"전체")) continue;
            String^ date = L"";
            Match^ m = Regex::Match(s, L"^(\\d{4})-(\\d{2})-(\\d{2})\\s+(\\d{2}):(\\d{2})");
            if (m->Success) {
                int y = Int32::Parse(m->Groups[1]->Value), mo = Int32::Parse(m->Groups[2]->Value), d = Int32::Parse(m->Groups[3]->Value);
                int h = Int32::Parse(m->Groups[4]->Value), mi = Int32::Parse(m->Groups[5]->Value);
                if (y < 1 || mo < 1 || mo > 12 || d < 1 || d > DateTime::DaysInMonth(y, mo) || h > 23 || mi > 59) { r->Invalid->Add(raw); continue; }
                date = String::Format(L"{0}-{1}-{2} {3}:{4}", m->Groups[1]->Value, m->Groups[2]->Value, m->Groups[3]->Value, m->Groups[4]->Value, m->Groups[5]->Value);
                s = s->Substring(m->Length);
            }
            String^ p = Plate(s);
            if (!Valid(p)) { r->Invalid->Add(raw); continue; }
            Vehicle^ v = gcnew Vehicle();
            v->Id = r->Vehicles->Count; v->Plate = p; v->Date = date; v->Raw = raw;
            r->Vehicles->Add(v);
            seen->Add(p);
        }
        r->Duplicates = r->Vehicles->Count - seen->Count;
        return r;
    }

    static bool Money(Object^ value, double% result) {
        String^ s = Regex::Replace((value == nullptr ? L"" : value->ToString())->Normalize(NormalizationForm::FormKC), L"[,\\s원₩]", L"");
        if (!Regex::IsMatch(s, L"^[+-]?(?:\\d+(?:\\.\\d*)?|\\.\\d+)(?:[eE][+-]?\\d+)?$")) return false;
        double n;
        if (!Double::TryParse(s, NumberStyles::Float, CultureInfo::InvariantCulture, n)) return false;
        if (Double::IsNaN(n) || Double::IsInfinity(n) || Math::Abs(n) > 9007199254740991.0) return false;
        result = n;
        return true;
    }

    static String^ VendorName(String^ v) {
        if (String::Equals(v, L"A")) return L"한빛탁송";
        if (String::Equals(v, L"B")) return L"오픈마일";
        if (String::Equals(v, L"C")) return L"렌톡";
        return v;
    }
    static String^ Meaning(String^ v) {
        if (String::Equals(v, L"A")) return L"주유/부대비용 총액";
        if (String::Equals(v, L"B")) return L"주유비";
        return L"슬랙봇 문의";
    }

    static String^ NormalizeState(String^ value) {
        String^ t = Regex::Replace(value == nullptr ? L"" : value, L"\\s+", L"")->Trim();
        if (!t->Length) return L"기타/미확인";
        if (Regex::IsMatch(t, L"취소|캔슬|cancelled|canceled|cancel", RegexOptions::IgnoreCase)) return L"탁송취소";
        if (Regex::IsMatch(t, L"탁송완료|배송완료|운행완료|배달완료|인도완료|^완료$")) return L"탁송완료";
        if (Regex::IsMatch(t, L"탁송중|운행중|운송중|배송중|이동중|진행중|^진행$|출발|픽업중|인수중")) return L"탁송 중";
        if (Regex::IsMatch(t, L"드라이버매칭|배정완료|배차완료|배정|배차|예약|접수|대기")) return L"배정완료";
        return L"기타/미확인";
    }
    static bool Complete(Record^ r) { return String::Equals(NormalizeState(r->State), L"탁송완료"); }
    static bool IsJeju(Record^ r) { return String::Equals(r->Vendor, L"C") && Regex::IsMatch(r->Origin == nullptr ? L"" : r->Origin, L"제주특별자치도|제주도"); }

    // ── 날짜·시간 ──
    static String^ DateText(String^ v) {
        if (v == nullptr || !v->Trim()->Length) return L"";
        String^ t = v->Trim();
        double n;
        if (Regex::IsMatch(t, L"^\\d{5}(?:\\.\\d+)?$") && Double::TryParse(t, NumberStyles::Float, CultureInfo::InvariantCulture, n) && n > 1000 && n < 100000) {
            DateTime epoch(1899, 12, 30);
            DateTime d = epoch.AddMilliseconds(JsRound(n * 86400000.0));
            return d.ToString(L"yyyy-MM-dd", CultureInfo::InvariantCulture);
        }
        Match^ m = Regex::Match(t, L"^(\\d{4})[./-](\\d{1,2})[./-](\\d{1,2})");
        if (m->Success) return m->Groups[1]->Value + L"-" + m->Groups[2]->Value->PadLeft(2, L'0') + L"-" + m->Groups[3]->Value->PadLeft(2, L'0');
        if (Regex::IsMatch(t, L"^\\d{8}$")) return t->Substring(0, 4) + L"-" + t->Substring(4, 2) + L"-" + t->Substring(6, 2);
        return t;
    }

    static String^ ExcelDateTime(double value) {
        if (Double::IsNaN(value) || Double::IsInfinity(value) || value < -600000 || value > 2900000) return L"";
        DateTime epoch(1899, 12, 30);
        DateTime d = epoch.AddMinutes(JsRound(value * 1440));
        String^ day = d.ToString(L"yyyy-MM-dd", CultureInfo::InvariantCulture);
        String^ time = d.ToString(L"HH:mm", CultureInfo::InvariantCulture);
        return String::Equals(time, L"00:00") ? day : day + L" " + time;
    }

    static String^ ScheduleTime(String^ value) {
        if (value == nullptr || !value->Trim()->Length) return L"";
        String^ text = value->Trim();
        double n;
        if (Regex::IsMatch(text, L"^(?:0(?:\\.\\d+)?|1(?:\\.0+)?)$") && Double::TryParse(text, NumberStyles::Float, CultureInfo::InvariantCulture, n) && n >= 0 && n < 1) {
            int mins = (int)JsRound(n * 1440) % 1440;
            int hh = mins / 60, mm = mins % 60;
            return hh.ToString(L"00") + L":" + mm.ToString(L"00");
        }
        Match^ m = Regex::Match(text, L"^(오전|오후|AM|PM)?\\s*(\\d{1,2})(?::(\\d{2})(?::\\d{2}(?:\\.\\d+)?)?|\\s*시(?:\\s*(\\d{1,2})\\s*분)?)\\s*(AM|PM)?$", RegexOptions::IgnoreCase);
        if (m->Success) {
            int hour = Int32::Parse(m->Groups[2]->Value);
            int min = m->Groups[3]->Success ? Int32::Parse(m->Groups[3]->Value) : m->Groups[4]->Success ? Int32::Parse(m->Groups[4]->Value) : 0;
            if (hour > 23 || min > 59) return text;
            String^ mer = (m->Groups[1]->Success && m->Groups[1]->Value->Length ? m->Groups[1]->Value : m->Groups[5]->Value)->ToUpperInvariant();
            if (String::Equals(mer, L"오전") || String::Equals(mer, L"AM")) hour = hour == 12 ? 0 : hour;
            if (String::Equals(mer, L"오후") || String::Equals(mer, L"PM")) hour = hour == 12 ? 12 : hour + 12;
            return hour.ToString(L"00") + L":" + min.ToString(L"00");
        }
        return text;
    }

    static bool IsHm(String^ s) { return Regex::IsMatch(s, L"^\\d{2}:\\d{2}$"); }

    static String^ ScheduleDateTime(String^ value) {
        if (value == nullptr || !value->Trim()->Length) return L"";
        String^ raw = value->Trim();
        double n;
        if (Regex::IsMatch(raw, L"^\\d{4,5}(?:\\.\\d+)?$") && Double::TryParse(raw, NumberStyles::Float, CultureInfo::InvariantCulture, n) && n >= 1000 && n < 100000)
            return ExcelDateTime(n);
        String^ t = Regex::Replace(raw->Normalize(NormalizationForm::FormKC), L"[\\u200B-\\u200D\\u2060\\uFEFF]", L"")->Trim();
        Match^ m = Regex::Match(t, L"^(\\d{4})\\s*[./\\-]\\s*(\\d{1,2})\\s*[./\\-]\\s*(\\d{1,2})\\.?(?:\\s*\\([월화수목금토일]\\))?(?:\\s*T?\\s*(.*))?$");
        if (m->Success) {
            String^ day = m->Groups[1]->Value + L"-" + m->Groups[2]->Value->PadLeft(2, L'0') + L"-" + m->Groups[3]->Value->PadLeft(2, L'0');
            String^ rest = m->Groups[4]->Success ? m->Groups[4]->Value : L"";
            String^ time = ScheduleTime(rest);
            if (!rest->Length || IsHm(time)) return time->Length ? day + L" " + time : day;
        }
        Match^ d = Regex::Match(t, L"^(\\d{4})(\\d{2})(\\d{2})(?:\\s+(.*))?$");
        if (d->Success) {
            String^ day = d->Groups[1]->Value + L"-" + d->Groups[2]->Value + L"-" + d->Groups[3]->Value;
            String^ rest = d->Groups[4]->Success ? d->Groups[4]->Value : L"";
            String^ time = ScheduleTime(rest);
            if (!rest->Length || IsHm(time)) return time->Length ? day + L" " + time : day;
        }
        Match^ inside = Regex::Match(t, L"(\\d{4})\\s*[./\\-]\\s*(\\d{1,2})\\s*[./\\-]\\s*(\\d{1,2})\\.?(?:\\s*\\([월화수목금토일]\\))?(?:\\s*T?\\s*((?:오전|오후|AM|PM)?\\s*\\d{1,2}:\\d{2}(?::\\d{2}(?:\\.\\d+)?)?(?:\\s*(?:AM|PM))?))?", RegexOptions::IgnoreCase);
        if (inside->Success) {
            int mo = Int32::Parse(inside->Groups[2]->Value), dd = Int32::Parse(inside->Groups[3]->Value);
            if (mo >= 1 && mo <= 12 && dd >= 1 && dd <= 31) {
                String^ day = inside->Groups[1]->Value + L"-" + inside->Groups[2]->Value->PadLeft(2, L'0') + L"-" + inside->Groups[3]->Value->PadLeft(2, L'0');
                String^ part = inside->Groups[4]->Success ? inside->Groups[4]->Value : L"";
                String^ time = part->Length ? ScheduleTime(part) : L"";
                if (!part->Length || IsHm(time)) return time->Length ? day + L" " + time : day;
            }
        }
        return t;
    }

    // 탁송일정은 3사 모두 'YYYY-MM-DD HH:MM'. 시간이 없으면 00:00을 붙여요.
    static String^ DispatchSchedule(String^ vendor, array<String^>^ row) {
        String^ value;
        if (String::Equals(vendor, L"A")) {
            String^ date = ScheduleDateTime(Str(row, 10));
            String^ time = ScheduleTime(Str(row, 11));
            value = time->Length ? (date->Length ? date->Substring(0, Math::Min(10, date->Length)) + L" " + time : time) : date;
        } else {
            value = ScheduleDateTime(Str(row, String::Equals(vendor, L"B") ? 2 : 3));
        }
        return DayRe->IsMatch(value) ? value + L" 00:00" : value;
    }

    // ── 업체 파일 ──
    static void LayoutWarnings(String^ sheetName, String^ vendor, List<Record^>^ list, int first, List<String^>^ out) {
        int sn = 0, sb = 0, fn = 0, fb = 0, cn = 0, cb = 0;
        for (int i = first; i < list->Count; ++i) {
            Record^ r = list[i];
            String^ s = r->Schedule == nullptr ? L"" : r->Schedule->Trim();
            if (s->Length) { ++sn; if (!Regex::IsMatch(s, L"^\\d{4}-\\d{2}-\\d{2}(?: \\d{2}:\\d{2})?$|^\\d{2}:\\d{2}$")) ++sb; }
            if (r->FeeRaw != nullptr && r->FeeRaw->Trim()->Length) { ++fn; if (!r->HasFee || r->Fee < 0) ++fb; }
            if (String::Equals(vendor, L"C") && r->CarrierFlag->Length) { ++cn; if (!String::Equals(r->CarrierFlag, L"Y") && !String::Equals(r->CarrierFlag, L"N")) ++cb; }
        }
        String^ sc = String::Equals(vendor, L"A") ? L"K·L" : String::Equals(vendor, L"B") ? L"C" : L"D";
        String^ fc = String::Equals(vendor, L"A") ? L"AP" : String::Equals(vendor, L"B") ? L"U" : L"S";
        String^ fmt = L"{0} 시트: {1}({2}열) {3}건 중 {4}건이 예상한 형식이 아니에요. 업체 양식이 바뀌었는지 확인해 주세요.";
        if (sb > 0 && sb * 2 > sn) out->Add(String::Format(fmt, sheetName, L"탁송일정", sc, sn, sb));
        if (fb > 0 && fb * 2 > fn) out->Add(String::Format(fmt, sheetName, L"탁송비용", fc, fn, fb));
        if (String::Equals(vendor, L"C") && cb > 0 && cb * 2 > cn) out->Add(String::Format(fmt, sheetName, L"캐리어 구분", L"J", cn, cb));
    }

    static VendorFile^ ReadSheets(List<Sheet^>^ sheets, String^ name) {
        VendorFile^ f = gcnew VendorFile();
        f->Name = name;
        for each (Sheet^ sheet in sheets) {
            Dictionary<String^, int>^ header = nullptr;
            String^ vendor = nullptr;
            int hi = -1;
            for (int i = 0; i < Math::Min(30, sheet->Rows->Count); ++i) {
                Dictionary<String^, int>^ h = gcnew Dictionary<String^, int>();
                array<String^>^ row = sheet->Rows[i];
                for (int j = 0; j < row->Length; ++j) { String^ k = Clean(row[j]); if (!h->ContainsKey(k)) h[k] = j; }
                if (h->ContainsKey(L"출발지 차량번호") && h->ContainsKey(L"운행상태") && h->ContainsKey(L"출발지 주소(현재차량 상세위치)")) vendor = L"C";
                else if (h->ContainsKey(L"차량번호") && h->ContainsKey(L"상태") && h->ContainsKey(L"주유/부대비용 총액")) vendor = L"A";
                else if (h->ContainsKey(L"차량번호") && h->ContainsKey(L"상태") && h->ContainsKey(L"주유비")) vendor = L"B";
                else continue;
                header = h; hi = i; break;
            }
            if (header == nullptr) continue;
            if (sheet->Rows->Count - hi > 100001) throw gcnew InvalidOperationException(L"한 시트는 100,000행까지 지원해요.");
            f->Sheets->Add(sheet->Name);
            int first = f->Records->Count;
            bool isA = String::Equals(vendor, L"A"), isB = String::Equals(vendor, L"B"), isC = String::Equals(vendor, L"C");
            for (int i = hi + 1; i < sheet->Rows->Count; ++i) {
                array<String^>^ row = sheet->Rows[i];
                String^ p = Plate(Get(row, header, isC ? L"출발지 차량번호" : L"차량번호"));
                if (!Valid(p)) {
                    for each (String^ v in row) if (Clean(v)->Length) { ++f->Ignored; break; }
                    continue;
                }
                Record^ r = gcnew Record();
                r->Plate = p; r->Vendor = vendor;
                r->State = Get(row, header, isC ? L"운행상태" : L"상태");
                r->RawCost = isC ? L"" : Get(row, header, isA ? L"주유/부대비용 총액" : L"주유비");
                if (isC) r->HasCost = false;
                else if (isA && !r->RawCost->Trim()->Length) { r->HasCost = true; r->Cost = 0; }
                else { double c = 0; r->HasCost = Money(r->RawCost, c); r->Cost = c; }
                r->Schedule = DispatchSchedule(vendor, row);
                int feeCol = isA ? 41 : isB ? 20 : 18;
                r->FeeRaw = Str(row, feeCol);
                double fee = 0; r->HasFee = Money(r->FeeRaw, fee); r->Fee = fee;
                r->CarrierFlag = isC ? Str(row, 9)->Trim()->ToUpperInvariant() : L"";
                r->Origin = Get(row, header, isC ? L"출발지 주소(현재차량 상세위치)" : isA ? L"출발지 주소" : L"출발지");
                r->DispatchDate = DateText(Str(row, isA ? 10 : isB ? 2 : 3));
                r->File = name; r->SheetName = sheet->Name; r->Row = i + 1;
                f->Records->Add(r);
            }
            LayoutWarnings(sheet->Name, vendor, f->Records, first, f->Warnings);
        }
        if (!f->Sheets->Count) throw gcnew InvalidOperationException(L"지원하는 A·B·C 양식을 찾지 못했어요. 원래 제목 행이 있는 .xlsx 파일을 첨부해 주세요.");
        return f;
    }

    static String^ Get(array<String^>^ row, Dictionary<String^, int>^ header, String^ key) {
        int j;
        return header->TryGetValue(key, j) ? Clean(Str(row, j)) : L"";
    }

    static String^ VendorsOf(VendorFile^ f) {
        SortedSet<String^>^ s = gcnew SortedSet<String^>();
        for each (Record^ r in f->Records) s->Add(VendorName(r->Vendor));
        return s->Count ? String::Join(L"·", s) : L"기록 없음";
    }

    // ── 조회 ──
    // 같은 차량의 기록 순서: 탁송일자 최신 → 나중에 불러온 파일·아래쪽 행. 날짜가 없는 건은 뒤로.
    static List<int>^ Rank(List<Record^>^ all) {
        List<int>^ idx = gcnew List<int>();
        for (int i = 0; i < all->Count; ++i) idx->Add(i);
        array<String^>^ keys = gcnew array<String^>(all->Count);
        for (int i = 0; i < all->Count; ++i) keys[i] = DayRe->IsMatch(all[i]->DispatchDate == nullptr ? L"" : all[i]->DispatchDate) ? all[i]->DispatchDate : L"";
        RankComparer^ c = gcnew RankComparer(keys);
        idx->Sort(gcnew Comparison<int>(c, &RankComparer::Compare));
        return idx;
    }

    static Record^ LatestRentok(List<Record^>^ all) {
        if (all == nullptr) return nullptr;
        for each (int i in Rank(all)) if (String::Equals(all[i]->Vendor, L"C")) return all[i];
        return nullptr;
    }

    static List<Candidate^>^ Candidates(List<Record^>^ all, List<int>^ ranked, bool fee) {
        List<Candidate^>^ list = gcnew List<Candidate^>();
        for each (int i in ranked) {
            Record^ r = all[i];
            Candidate^ c = gcnew Candidate();
            if (fee) {
                if (!r->HasFee || r->Fee < 0) continue;
                c->Number = r->Fee; c->Text = r->Fee.ToString(L"R", CultureInfo::InvariantCulture);
            } else {
                if (r->Schedule == nullptr || !r->Schedule->Trim()->Length) continue;
                c->Text = r->Schedule;
            }
            c->Id = i; c->Vendor = r->Vendor;
            c->Source = String::Format(L"{0} / {1} / {2}행", r->File, r->SheetName, r->Row);
            c->State = NormalizeState(r->State);
            list->Add(c);
        }
        return list;
    }

    static int DistinctCount(List<Candidate^>^ list) {
        HashSet<String^>^ s = gcnew HashSet<String^>();
        for each (Candidate^ c in list) s->Add(c->Text);
        return s->Count;
    }

    static Candidate^ FindById(List<Candidate^>^ list, int id) {
        for each (Candidate^ c in list) if (c->Id == id) return c;
        return nullptr;
    }

    // 기록 한 건으로 상태·업체·출발지·비용 구분 칸을 만들어요. 캐리어 구분은 렌톡 기록에서 읽어요.
    static void RecordView(Result^ v, Record^ selected, Record^ rentok) {
        String^ flag = rentok != nullptr ? rentok->CarrierFlag : L"";
        v->CarrierFlag = flag;
        v->CarrierType = rentok == nullptr ? L"—" : String::Equals(flag, L"Y") ? L"캐리어탁송" : String::Equals(flag, L"N") ? L"일반탁송" : L"확인 필요";
        bool done = selected != nullptr && Complete(selected);
        v->HasAmount = false; v->Amount = 0; v->Meaning = L"";
        if (selected == nullptr) v->Status = L"missing";
        else if (!done) v->Status = L"incomplete";
        else if (String::Equals(selected->Vendor, L"C")) {
            bool y = String::Equals(flag, L"Y");
            v->Status = y ? L"carrier" : L"slack";
            v->Meaning = y ? L"캐리어탁송 (문의 제외)" : Meaning(L"C");
        } else if (selected->HasCost) {
            v->Status = L"confirmed"; v->HasAmount = true; v->Amount = Round10(selected->Cost); v->Meaning = Meaning(selected->Vendor);
        } else {
            v->Status = L"cost"; v->Meaning = Meaning(selected->Vendor);
        }
        v->RawState = selected != nullptr ? NormalizeState(selected->State) : L"";
        v->Vendor = selected != nullptr ? VendorName(selected->Vendor) : L"";
        v->DispatchDate = selected != nullptr ? selected->DispatchDate : L"";
        v->Origin = selected != nullptr ? selected->Origin : L"";
        v->Jeju = selected != nullptr && IsJeju(selected);
        v->Carrier = String::Equals(flag, L"Y");
        v->CInquiry = done && String::Equals(selected->Vendor, L"C") && !String::Equals(flag, L"Y");
        v->Sources = selected != nullptr ? String::Format(L"{0} / {1} / {2}행", selected->File, selected->SheetName, selected->Row) : L"";
    }

    static void SetFee(Result^ r, Candidate^ c) {
        r->SelectedFeeId = c != nullptr ? c->Id : -1;
        r->HasFee = c != nullptr; r->Fee = c != nullptr ? c->Number : 0;
        r->HasVat = c != nullptr; r->Vat = c != nullptr ? Vat(c->Number) : 0;
    }

    static bool UseCandidate(Result^ result, bool schedule, int id) {
        List<Candidate^>^ list = schedule ? result->ScheduleCandidates : result->FeeCandidates;
        Candidate^ chosen = FindById(list, id);
        if (chosen == nullptr) return false;
        if (schedule) {
            result->SelectedScheduleId = chosen->Id;
            result->Schedule = chosen->Text;
            result->ScheduleConflict = false;
            SetFee(result, FindById(result->FeeCandidates, chosen->Id));
            result->FeeConflict = false;
        } else {
            SetFee(result, chosen);
            result->FeeConflict = false;
        }
        // 고른 기록으로 조회 상태·업체·출발지·비용 구분 등 나머지 칸도 바꿔요.
        if (result->Records != nullptr && chosen->Id >= 0 && chosen->Id < result->Records->Count) {
            Record^ record = result->Records[chosen->Id];
            Result^ view = gcnew Result();
            RecordView(view, record, String::Equals(record->Vendor, L"C") ? record : LatestRentok(result->Records));
            if (result->SlackReviewed && view->CInquiry) {
                view->HasAmount = result->HasSlackAmount; view->Amount = result->SlackAmount;
                view->Status = view->HasAmount ? L"confirmed" : L"slack";
                view->Meaning = L"슬랙봇 확인";
            } else {
                result->SlackReviewed = false; result->SlackPending = false;
            }
            result->CopyViewFrom(view);
        }
        return true;
    }

    // 차량목록에 날짜·시간을 넣었으면 그 값을 탁송일정으로 써요.
    static void ApplyInputSchedule(Result^ result, String^ date, bool feeDiffers) {
        List<Candidate^>^ list = result->ScheduleCandidates;
        Candidate^ hit = nullptr;
        for each (Candidate^ c in list) if (String::Equals(c->Text, date)) { hit = c; break; }
        if (hit == nullptr)
            for each (Candidate^ c in list)
                if (c->Text->Length >= 10 && date->Length >= 10 && String::Equals(c->Text->Substring(0, 10), date->Substring(0, 10))) { hit = c; break; }
        if (hit != nullptr && result->ScheduleConflict) UseCandidate(result, true, hit->Id);
        else if (hit == nullptr && result->ScheduleConflict) {
            result->ScheduleConflict = false; result->SelectedScheduleId = -1;
            result->FeeConflict = feeDiffers;
        }
        result->Schedule = date;
        result->ScheduleFromInput = true;
        bool exact = false;
        for each (Candidate^ c in list) if (String::Equals(c->Text, date)) exact = true;
        result->ScheduleMismatch = list->Count > 0 && !exact;
        if (!result->ScheduleConflict && !result->FeeConflict) result->Records = nullptr;
    }

    static List<Result^>^ Lookup(List<Vehicle^>^ input, List<VendorFile^>^ files) {
        Dictionary<String^, List<Record^>^>^ source = gcnew Dictionary<String^, List<Record^>^>();
        Dictionary<String^, int>^ counts = gcnew Dictionary<String^, int>();
        for each (VendorFile^ f in files)
            for each (Record^ r in f->Records) {
                List<Record^>^ l;
                if (!source->TryGetValue(r->Plate, l)) { l = gcnew List<Record^>(); source[r->Plate] = l; }
                l->Add(r);
            }
        for each (Vehicle^ v in input) { int n = 0; counts->TryGetValue(v->Plate, n); counts[v->Plate] = n + 1; }

        List<Result^>^ results = gcnew List<Result^>();
        for each (Vehicle^ v in input) {
            List<Record^>^ all;
            if (!source->TryGetValue(v->Plate, all)) all = gcnew List<Record^>();
            List<int>^ ranked = Rank(all);
            Record^ selected = ranked->Count ? all[ranked[0]] : nullptr;
            Record^ rentok = nullptr;
            for each (int i in ranked) if (String::Equals(all[i]->Vendor, L"C")) { rentok = all[i]; break; }

            Result^ r = gcnew Result();
            r->Id = v->Id; r->Plate = v->Plate; r->Date = v->Date; r->Raw = v->Raw;
            RecordView(r, selected, rentok);
            r->ScheduleCandidates = Candidates(all, ranked, false);
            r->FeeCandidates = Candidates(all, ranked, true);
            r->ScheduleConflict = DistinctCount(r->ScheduleCandidates) > 1;
            bool feeDiffers = DistinctCount(r->FeeCandidates) > 1;
            r->FeeConflict = !r->ScheduleConflict && feeDiffers;
            Candidate^ cs = r->ScheduleConflict || !r->ScheduleCandidates->Count ? nullptr : r->ScheduleCandidates[0];
            Candidate^ cf = feeDiffers || !r->FeeCandidates->Count ? nullptr : r->FeeCandidates[0];
            r->Schedule = cs != nullptr ? cs->Text : L"";
            r->SelectedScheduleId = cs != nullptr ? cs->Id : -1;
            SetFee(r, cf);
            r->InputDuplicate = counts[v->Plate] > 1;
            r->MatchedCount = all->Count;
            r->Records = r->ScheduleConflict || feeDiffers ? all : nullptr;
            if (v->Date->Length) ApplyInputSchedule(r, v->Date, feeDiffers);
            results->Add(r);
        }
        return results;
    }

    static List<Result^>^ Unique(IEnumerable<Result^>^ rows) {
        List<String^>^ order = gcnew List<String^>();
        Dictionary<String^, Result^>^ map = gcnew Dictionary<String^, Result^>();
        for each (Result^ r in rows) {
            if (!map->ContainsKey(r->Plate)) order->Add(r->Plate);
            map[r->Plate] = r;
        }
        List<Result^>^ list = gcnew List<Result^>();
        for each (String^ p in order) list->Add(map[p]);
        return list;
    }

    // ── 표시 ──
    static bool InProgress(Result^ r) {
        return String::Equals(r->Status, L"incomplete") && (String::Equals(r->RawState, L"탁송 중") || String::Equals(r->RawState, L"배정완료"));
    }
    static bool Unresolved(Result^ r) { return r->ScheduleConflict || r->FeeConflict; }

    static String^ StatusLabel(Result^ r) {
        if (r->SlackPending) return L"확인 중";
        if (InProgress(r)) return L"진행 중";
        String^ s = r->Status;
        if (String::Equals(s, L"confirmed")) return L"금액 확인";
        if (String::Equals(s, L"missing")) return L"미조회";
        if (String::Equals(s, L"incomplete")) return L"완료 건 없음";
        if (String::Equals(s, L"duplicate")) return L"완료 중복";
        if (String::Equals(s, L"cost")) return L"비용 확인";
        if (String::Equals(s, L"slack")) return L"슬랙봇 문의";
        if (String::Equals(s, L"carrier")) return L"캐리어탁송 · 문의 제외";
        return s;
    }

    // 필터: all confirmed missing progress jeju carrier slack slack-replies review
    static bool Includes(Result^ r, String^ f) {
        if (String::Equals(f, L"all")) return true;
        if (String::Equals(f, L"confirmed")) return String::Equals(r->Status, L"confirmed");
        if (String::Equals(f, L"missing")) return String::Equals(r->Status, L"missing");
        if (String::Equals(f, L"progress")) return InProgress(r);
        if (String::Equals(f, L"jeju")) return r->Jeju;
        if (String::Equals(f, L"carrier")) return r->Carrier;
        if (String::Equals(f, L"slack")) return r->CInquiry && !r->Jeju && (!r->SlackReviewed || r->SlackPending);
        if (String::Equals(f, L"slack-replies")) return r->SlackReviewed;
        if (String::Equals(f, L"review"))
            return (!String::Equals(r->Status, L"confirmed") && !String::Equals(r->Status, L"carrier")) || r->InputDuplicate
                || String::Equals(r->CarrierType, L"확인 필요") || Unresolved(r);
        return false;
    }

    static String^ Notes(Result^ r) {
        List<String^>^ n = gcnew List<String^>();
        if (r->InputDuplicate) n->Add(L"입력 중복");
        if (r->Jeju) n->Add(L"제주 출발");
        if (r->Carrier) n->Add(L"캐리어탁송");
        else if (String::Equals(r->CarrierType, L"확인 필요")) n->Add(L"캐리어 여부 확인 필요");
        if (r->CInquiry) n->Add(L"렌톡 문의");
        if (r->ScheduleConflict) n->Add(L"일정 중첩 · 선택 필요");
        if (r->ScheduleMismatch) n->Add(L"업체 일정과 다름");
        if (r->FeeConflict) n->Add(L"탁송비용 중첩 · 선택 필요");
        return String::Join(L" · ", n);
    }

    static array<String^>^ Headers() {
        return gcnew array<String^>{ L"탁송일정", L"차량번호", L"주유비용/충전비용(원)", L"탁송비용(원)", L"부가세(원)", L"비용 구분",
            L"조회 상태", L"입력 일시", L"업체", L"탁송 구분", L"출발지", L"메모", L"원본 위치" };
    }

    // 숫자 칸은 Double^로 돌려줘요 (없으면 nullptr).
    static array<Object^>^ Values(Result^ r) {
        Object^ amount = r->SlackPending ? safe_cast<Object^>(gcnew String(L"확인 중")) : r->HasAmount ? safe_cast<Object^>(r->Amount) : nullptr;
        Object^ fee = r->HasFee ? safe_cast<Object^>(r->Fee) : nullptr;
        Object^ vat = r->HasVat ? safe_cast<Object^>(r->Vat) : nullptr;
        return gcnew array<Object^>{ r->Schedule, r->Plate, amount, fee, vat, r->Meaning, StatusLabel(r), r->Date, r->Vendor,
            r->CarrierType, r->Origin, Notes(r), r->Sources };
    }

    static String^ Plain(Object^ v) {
        if (v == nullptr) return L"";
        Double^ d = dynamic_cast<Double^>(v);
        return d != nullptr ? d->ToString(L"R", CultureInfo::InvariantCulture) : v->ToString();
    }

    // 자체 시험에서 WorkTool 원본 결과와 전 항목을 비교할 때 써요.
    static String^ TextExport(List<Result^>^ rows) {
        StringBuilder^ sb = gcnew StringBuilder(L"﻿");
        sb->Append(String::Join(L"\t", Headers()));
        for each (Result^ r in Unique(rows)) {
            sb->Append(L"\r\n");
            array<Object^>^ v = Values(r);
            for (int i = 0; i < v->Length; ++i) {
                if (i) sb->Append(L"\t");
                sb->Append(Regex::Replace(Plain(v[i]), L"[\\t\\r\\n]", L" "));
            }
        }
        return sb->ToString();
    }

    // ── 슬랙봇 답변 ──
    // 반환: 0 = 형식 오류, 1 = 금액, 2 = 확인 중
    static int SlackSingleValue(String^ value, double% amount) {
        String^ token = value->Trim();
        if (String::Equals(Regex::Replace(token, L"\\s+", L""), L"확인중")) return 2;
        if (String::Equals(token->ToUpperInvariant(), L"X")) { amount = 0; return 1; }
        Match^ m = Regex::Match(token, L"^(?:₩\\s*)?(?<number>[0-9]+|[0-9]{1,3}(?<separator>[,.])[0-9]{3}(?:\\k<separator>[0-9]{3})*)\\s*원?$");
        if (!m->Success) return 0;
        double n;
        if (!Double::TryParse(Regex::Replace(m->Groups[L"number"]->Value, L"[,.]", L""), NumberStyles::None, CultureInfo::InvariantCulture, n) || n > 9007199254740991.0) return 0;
        amount = Round10(n);
        return 1;
    }

    static int SlackValue(String^ value, double% amount) {
        array<String^>^ sides = value->Split(L'=');
        if (sides->Length == 1) return SlackSingleValue(value, amount);
        if (sides->Length != 2) return 0;

        array<String^>^ parts = sides[0]->Split(L'/');
        if (parts->Length < 2) return 0;
        double ignored;
        for each (String^ part in parts)
            if (SlackSingleValue(part, ignored) != 1) return 0;

        return SlackSingleValue(sides[1], amount) == 1 ? 1 : 0;
    }

    static SlackOutcome^ ApplySlackReplies(String^ text, List<Result^>^ rows) {
        Dictionary<String^, List<Result^>^>^ eligible = gcnew Dictionary<String^, List<Result^>^>();
        Dictionary<String^, int>^ kinds = gcnew Dictionary<String^, int>();
        Dictionary<String^, double>^ amounts = gcnew Dictionary<String^, double>();
        List<String^>^ order = gcnew List<String^>();
        HashSet<String^>^ conflicts = gcnew HashSet<String^>();
        List<String^>^ issues = gcnew List<String^>();
        for each (Result^ r in rows) {
            if (!r->CInquiry) continue;
            List<Result^>^ l;
            if (!eligible->TryGetValue(r->Plate, l)) { l = gcnew List<Result^>(); eligible[r->Plate] = l; }
            l->Add(r);
        }
        array<String^>^ lines = Regex::Split(text == nullptr ? L"" : text, L"\\r\\n|\\r|\\n");
        for (int index = 0; index < lines->Length; ++index) {
            String^ line = lines[index]->Trim()->Normalize(NormalizationForm::FormKC);
            if (!line->Length) continue;
            Match^ split = Regex::Match(line, L"^(.+?)\\s*[-–—−]\\s*(.+)$");
            String^ key = split->Success ? Plate(split->Groups[1]->Value) : L"";
            double amount = 0;
            int kind = split->Success ? SlackValue(split->Groups[2]->Value, amount) : 0;
            if (!Valid(key) || kind == 0) { issues->Add(String::Format(L"{0}줄: 차량번호와 값 형식을 확인해 주세요.", index + 1)); continue; }
            if (!eligible->ContainsKey(key)) { issues->Add(String::Format(L"{0}줄: {1}은(는) 현재 슬랙봇 확인 대상이 아니에요.", index + 1, key)); continue; }
            int pk;
            if (kinds->TryGetValue(key, pk)) {
                bool same = pk == kind && (kind == 2 || amounts[key] == amount);
                if (!same) {
                    if (!conflicts->Contains(key)) issues->Add(key + L": 서로 다른 값이 있어 반영하지 않았어요.");
                    conflicts->Add(key);
                }
            } else {
                kinds[key] = kind; amounts[key] = amount; order->Add(key);
            }
        }
        int applied = 0;
        for each (String^ key in order) {
            if (conflicts->Contains(key)) continue;
            bool pending = kinds[key] == 2;
            for each (Result^ r in eligible[key]) {
                r->SlackPending = pending;
                r->SlackReviewed = true;
                r->HasAmount = !pending; r->Amount = pending ? 0 : amounts[key];
                r->HasSlackAmount = !pending; r->SlackAmount = r->Amount;
                r->Status = pending ? L"slack" : L"confirmed";
                r->Meaning = L"슬랙봇 확인";
            }
            ++applied;
        }
        SlackOutcome^ o = gcnew SlackOutcome();
        o->Applied = applied; o->Issues = issues;
        return o;
    }

    static String^ InquiryText(List<Result^>^ rows) {
        List<String^>^ plates = gcnew List<String^>();
        for each (Result^ r in rows) plates->Add(r->Plate);
        return L"[일반차량]\n" + String::Join(L"\n", plates);
    }
};

} // namespace Delivery

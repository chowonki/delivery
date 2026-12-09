// 탁송체크 조회 규칙 — WorkTool dispatch.js를 그대로 옮겼어요.
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;

namespace DeliveryCheck
{
    sealed class Record
    {
        public string Plate, Vendor, State, RawCost, Schedule, FeeRaw, CarrierFlag, Origin, DispatchDate, File, SheetName;
        public bool HasCost, HasFee;
        public double Cost, Fee;
        public int Row;
    }

    sealed class Candidate
    {
        public int Id;
        public string Text, Vendor, Source, State;
        public double Number;
    }

    sealed class VendorFile
    {
        public string Name, Path;
        public readonly List<Record> Records = new List<Record>();
        public readonly List<string> Sheets = new List<string>(), Warnings = new List<string>();
        public int Ignored;
    }

    sealed class Vehicle
    {
        public int Id;
        public string Plate, Date, Raw;
    }

    sealed class ParsedInput
    {
        public readonly List<Vehicle> Vehicles = new List<Vehicle>();
        public readonly List<string> Invalid = new List<string>();
        public int Duplicates;
    }

    sealed class Result
    {
        // 입력
        public int Id;
        public string Plate, Date, Raw;
        // 기록에서 만든 칸
        public string Status, RawState, Meaning, Vendor, DispatchDate, Origin, CarrierFlag, CarrierType, Sources;
        public bool HasAmount, Jeju, Carrier, CInquiry;
        public double Amount;
        // 일정·비용
        public string Schedule;
        public int SelectedScheduleId = -1, SelectedFeeId = -1;
        public List<Candidate> ScheduleCandidates, FeeCandidates;
        public bool ScheduleConflict, FeeConflict, HasFee, HasVat;
        public double Fee, Vat;
        public bool InputDuplicate, ScheduleFromInput, ScheduleMismatch;
        public int MatchedCount;
        public List<Record> Records;
        // 슬랙봇 답변
        public bool SlackReviewed, SlackPending, HasSlackAmount;
        public double SlackAmount;
        // 화면 표시
        public bool Copied, Done;

        public void CopyViewFrom(Result v)
        {
            Status = v.Status; RawState = v.RawState; HasAmount = v.HasAmount; Amount = v.Amount; Meaning = v.Meaning;
            Vendor = v.Vendor; DispatchDate = v.DispatchDate; Origin = v.Origin; Jeju = v.Jeju; Carrier = v.Carrier;
            CarrierFlag = v.CarrierFlag; CarrierType = v.CarrierType; CInquiry = v.CInquiry; Sources = v.Sources;
        }

        public Result SnapshotReply() => new Result
        {
            SlackReviewed = SlackReviewed, SlackPending = SlackPending, HasSlackAmount = HasSlackAmount, SlackAmount = SlackAmount,
            HasAmount = HasAmount, Amount = Amount, Status = Status, Meaning = Meaning,
        };

        public void RestoreReply(Result s)
        {
            SlackReviewed = s.SlackReviewed; SlackPending = s.SlackPending; HasSlackAmount = s.HasSlackAmount; SlackAmount = s.SlackAmount;
            HasAmount = s.HasAmount; Amount = s.Amount; Status = s.Status; Meaning = s.Meaning;
        }
    }

    sealed class SlackOutcome
    {
        public int Applied;
        public List<string> Issues;
    }

    static class Rules
    {
        static readonly Regex PlateRe = new Regex(@"^(?:[가-힣]{2})?[0-9]{2,3}[가-힣][0-9]{4}$");
        // 글 속 차량번호 (지역 이름은 실제 지역만: "홍길동123가4567"의 "길동"을 지역으로 읽지 않게)
        static readonly Regex PlateInText = new Regex(
            @"(?<![0-9])((?:(?:서울|부산|대구|인천|광주|대전|울산|세종|경기|강원|충북|충남|전북|전남|경북|경남|제주)\s*)?[0-9]{2,3}\s*[가-힣]\s*[0-9]{4})(?![0-9])");

        // 전각 숫자(０-９)는 보통 숫자로 바꿔요. (NFKC는 자모까지 바꿔서 쓰지 않아요)
        static string HalfDigits(string s) => Regex.Replace(s ?? "", "[\\uFF10-\\uFF19]", m => ((char)(m.Value[0] - 0xFF10 + '0')).ToString());
        static string HeaderKey(string s) => Regex.Replace(Clean(s), @"\s", "");
        static readonly Regex DayRe = new Regex(@"^\d{4}-\d{2}-\d{2}$");
        static readonly CultureInfo Inv = CultureInfo.InvariantCulture;

        // ───────────── 기본 ─────────────
        public static string Clean(string v) => v == null ? "" : v.Normalize(NormalizationForm.FormC).Trim();
        public static string Str(string[] row, int i) => row != null && i >= 0 && i < row.Length && row[i] != null ? row[i] : "";
        static double JsRound(double x) => Math.Floor(x + 0.5);
        public static double Round10(double n) => Math.Sign(n) * JsRound((Math.Abs(n) + 2.220446049250313e-16) / 10) * 10;
        static double VatOf(double fee) => JsRound(fee * 10 / 100);

        public static string Plate(string value)
        {
            string s = Regex.Replace(HalfDigits(value).Normalize(NormalizationForm.FormC), @"[\s\u200b\uFEFF]", "");
            var m = Regex.Match(s, @"^([가-힣]{2})?(\d{2,3})(.*)$");
            if (!m.Success) return s;
            string rest = m.Groups[3].Value;
            const string ls = "ㄱㄲㄴㄷㄸㄹㅁㅂㅃㅅㅆㅇㅈㅉㅊㅋㅌㅍㅎ";
            const string vs = "ㅏㅐㅑㅒㅓㅔㅕㅖㅗㅘㅙㅚㅛㅜㅝㅞㅟㅠㅡㅢㅣ";
            const string ts = "ㄱㄲㄳㄴㄵㄶㄷㄹㄺㄻㄼㄽㄾㄿㅀㅁㅂㅄㅅㅆㅇㅈㅊㅋㅌㅍㅎ";
            if (rest.Length < 2) return s;
            int l = ls.IndexOf(rest[0]), v = vs.IndexOf(rest[1]);
            if (l < 0 || v < 0) return s;
            int t = rest.Length > 2 ? ts.IndexOf(rest[2]) : -1;
            int used = t >= 0 ? 3 : 2;
            t = t >= 0 ? t + 1 : 0;
            char syllable = (char)(44032 + l * 588 + v * 28 + t);
            return m.Groups[1].Value + m.Groups[2].Value + syllable + rest.Substring(used);
        }
        public static bool Valid(string p) => PlateRe.IsMatch(Plate(p));

        public static ParsedInput ParseInput(string text)
        {
            var r = new ParsedInput();
            var seen = new HashSet<string>();
            foreach (string raw in Regex.Split(text ?? "", "\r\n|[\r\n\u2028\u2029]"))
            {
                string s = Regex.Replace(HalfDigits(raw).Trim().Normalize(NormalizationForm.FormC), "[\\u2010-\\u2015\\u2212\\uFF0D]", "-");
                s = Regex.Replace(s, @"^(?:[-*•·▶►▪◦]\s*|\(?[0-9]{1,2}[.)]\s+)", "").Trim();   // 글머리·번호 목록
                if (s.Length == 0 || s.StartsWith("전체")) continue;
                string date = "";
                var m = Regex.Match(s, @"^([0-9]{4})\s*[-./]\s*([0-9]{1,2})\s*[-./]\s*([0-9]{1,2})\.?\s+([0-9]{1,2}):([0-9]{2})");
                if (m.Success)
                {
                    int y = int.Parse(m.Groups[1].Value), mo = int.Parse(m.Groups[2].Value), d = int.Parse(m.Groups[3].Value);
                    int h = int.Parse(m.Groups[4].Value), mi = int.Parse(m.Groups[5].Value);
                    if (y < 1 || mo < 1 || mo > 12 || d < 1 || d > DateTime.DaysInMonth(y, mo) || h > 23 || mi > 59) { r.Invalid.Add(raw); continue; }
                    date = $"{y:0000}-{mo:00}-{d:00} {h:00}:{mi:00}";
                    s = s.Substring(m.Length);
                }
                string p = Plate(s);
                var plates = new List<string>();
                if (Valid(p)) plates.Add(p);
                else   // 메모가 붙은 줄("123가4567 (렌트)")이나 여러 대("12가3456, 34나5678")는 줄 속 차량번호를 꺼내요
                    foreach (Match pm in PlateInText.Matches(s))
                    {
                        string q = Plate(pm.Groups[1].Value);
                        if (Valid(q) && !plates.Contains(q)) plates.Add(q);
                    }
                if (plates.Count == 0) { r.Invalid.Add(raw); continue; }
                foreach (string q in plates)
                {
                    r.Vehicles.Add(new Vehicle { Id = r.Vehicles.Count, Plate = q, Date = plates.Count == 1 ? date : "", Raw = raw });
                    seen.Add(q);
                }
            }
            r.Duplicates = r.Vehicles.Count - seen.Count;
            return r;
        }

        public static bool Money(string value, out double result)
        {
            result = 0;
            string s = Regex.Replace((value ?? "").Normalize(NormalizationForm.FormKC), @"[,\s원₩]", "");
            if (!Regex.IsMatch(s, @"^[+-]?(?:\d+(?:\.\d*)?|\.\d+)(?:[eE][+-]?\d+)?$")) return false;
            if (!double.TryParse(s, NumberStyles.Float, Inv, out double n)) return false;
            if (double.IsNaN(n) || double.IsInfinity(n) || Math.Abs(n) > 9007199254740991.0) return false;
            result = n;
            return true;
        }

        public static string VendorName(string v) => v == "A" ? "한빛탁송" : v == "B" ? "오픈마일" : v == "C" ? "렌톡" : v;
        static string MeaningOf(string v) => v == "A" ? "주유/부대비용 총액" : v == "B" ? "주유비" : "슬랙봇 문의";

        public static string NormalizeState(string value)
        {
            string t = Regex.Replace(value ?? "", @"\s+", "").Trim();
            if (t.Length == 0) return "기타/미확인";
            if (Regex.IsMatch(t, "취소|캔슬|cancelled|canceled|cancel", RegexOptions.IgnoreCase)) return "탁송취소";
            if (Regex.IsMatch(t, "탁송완료|배송완료|운행완료|배달완료|인도완료|^완료$")) return "탁송완료";
            if (Regex.IsMatch(t, "탁송중|운행중|운송중|배송중|이동중|진행중|^진행$|출발|픽업중|인수중")) return "탁송 중";
            if (Regex.IsMatch(t, "드라이버매칭|배정완료|배차완료|배정|배차|예약|접수|대기")) return "배정완료";
            return "기타/미확인";
        }
        static bool Complete(Record r) => NormalizeState(r.State) == "탁송완료";
        static bool IsJeju(Record r) => r.Vendor == "C" && Regex.IsMatch(r.Origin ?? "", "제주특별자치도|제주도");

        // ───────────── 날짜·시간 ─────────────
        static readonly DateTime Epoch = new DateTime(1899, 12, 30);

        public static string DateText(string v)
        {
            if (v == null || v.Trim().Length == 0) return "";
            string t = v.Trim();
            if (Regex.IsMatch(t, @"^\d{5}(?:\.\d+)?$") && double.TryParse(t, NumberStyles.Float, Inv, out double n) && n > 1000 && n < 100000)
                return Epoch.AddMilliseconds(JsRound(n * 86400000.0)).ToString("yyyy-MM-dd", Inv);
            var m = Regex.Match(t, @"^(\d{4})\s*(?:[./-]|년)\s*(\d{1,2})\s*(?:[./-]|월)\s*(\d{1,2})");
            if (m.Success) return m.Groups[1].Value + "-" + m.Groups[2].Value.PadLeft(2, '0') + "-" + m.Groups[3].Value.PadLeft(2, '0');
            if (Regex.IsMatch(t, @"^\d{8}$")) return t.Substring(0, 4) + "-" + t.Substring(4, 2) + "-" + t.Substring(6, 2);
            return t;
        }

        static string ExcelDateTime(double value)
        {
            if (double.IsNaN(value) || double.IsInfinity(value) || value < -600000 || value > 2900000) return "";
            var d = Epoch.AddMinutes(JsRound(value * 1440));
            string day = d.ToString("yyyy-MM-dd", Inv), time = d.ToString("HH:mm", Inv);
            return time == "00:00" ? day : day + " " + time;
        }

        public static string ScheduleTime(string value)
        {
            if (value == null || value.Trim().Length == 0) return "";
            string text = value.Trim();
            if (Regex.IsMatch(text, @"^(?:0(?:\.\d+)?|1(?:\.0+)?)$") && double.TryParse(text, NumberStyles.Float, Inv, out double n) && n >= 0 && n < 1)
            {
                int mins = (int)JsRound(n * 1440) % 1440;
                return $"{mins / 60:00}:{mins % 60:00}";
            }
            var m = Regex.Match(text, @"^(오전|오후|AM|PM)?\s*(\d{1,2})(?::(\d{2})(?::\d{2}(?:\.\d+)?)?|\s*시(?:\s*(\d{1,2})\s*분)?)\s*(AM|PM)?$", RegexOptions.IgnoreCase);
            if (m.Success)
            {
                int hour = int.Parse(m.Groups[2].Value);
                int min = m.Groups[3].Success ? int.Parse(m.Groups[3].Value) : m.Groups[4].Success ? int.Parse(m.Groups[4].Value) : 0;
                if (hour > 23 || min > 59) return text;
                string mer = (m.Groups[1].Success && m.Groups[1].Value.Length > 0 ? m.Groups[1].Value : m.Groups[5].Value).ToUpperInvariant();
                if (mer == "오전" || mer == "AM") hour = hour == 12 ? 0 : hour;
                if (mer == "오후" || mer == "PM") hour = hour == 12 ? 12 : hour + 12;
                return $"{hour:00}:{min:00}";
            }
            return text;
        }

        static bool IsHm(string s) => Regex.IsMatch(s, @"^\d{2}:\d{2}$");

        public static string ScheduleDateTime(string value)
        {
            if (value == null || value.Trim().Length == 0) return "";
            string raw = value.Trim();
            if (Regex.IsMatch(raw, @"^\d{4,5}(?:\.\d+)?$") && double.TryParse(raw, NumberStyles.Float, Inv, out double n) && n >= 1000 && n < 100000)
                return ExcelDateTime(n);
            string t = Regex.Replace(raw.Normalize(NormalizationForm.FormKC), @"[\u200b-\u200D\u2060\uFEFF]", "").Trim();
            var m = Regex.Match(t, @"^(\d{4})\s*(?:[./\-]|년)\s*(\d{1,2})\s*(?:[./\-]|월)\s*(\d{1,2})\s*일?\.?(?:\s*\([월화수목금토일]\))?(?:\s*T?\s*(.*))?$");
            if (m.Success)
            {
                string day = m.Groups[1].Value + "-" + m.Groups[2].Value.PadLeft(2, '0') + "-" + m.Groups[3].Value.PadLeft(2, '0');
                string rest = m.Groups[4].Success ? m.Groups[4].Value : "";
                string time = ScheduleTime(rest);
                if (rest.Length == 0 || IsHm(time)) return time.Length > 0 ? day + " " + time : day;
            }
            var d = Regex.Match(t, @"^(\d{4})(\d{2})(\d{2})(?:\s+(.*))?$");
            if (d.Success)
            {
                string day = d.Groups[1].Value + "-" + d.Groups[2].Value + "-" + d.Groups[3].Value;
                string rest = d.Groups[4].Success ? d.Groups[4].Value : "";
                string time = ScheduleTime(rest);
                if (rest.Length == 0 || IsHm(time)) return time.Length > 0 ? day + " " + time : day;
            }
            var inside = Regex.Match(t, @"(\d{4})\s*[./\-]\s*(\d{1,2})\s*[./\-]\s*(\d{1,2})\.?(?:\s*\([월화수목금토일]\))?(?:\s*T?\s*((?:오전|오후|AM|PM)?\s*\d{1,2}:\d{2}(?::\d{2}(?:\.\d+)?)?(?:\s*(?:AM|PM))?))?", RegexOptions.IgnoreCase);
            if (inside.Success)
            {
                int mo = int.Parse(inside.Groups[2].Value), dd = int.Parse(inside.Groups[3].Value);
                if (mo >= 1 && mo <= 12 && dd >= 1 && dd <= 31)
                {
                    string day = inside.Groups[1].Value + "-" + inside.Groups[2].Value.PadLeft(2, '0') + "-" + inside.Groups[3].Value.PadLeft(2, '0');
                    string part = inside.Groups[4].Success ? inside.Groups[4].Value : "";
                    string time = part.Length > 0 ? ScheduleTime(part) : "";
                    if (part.Length == 0 || IsHm(time)) return time.Length > 0 ? day + " " + time : day;
                }
            }
            return t;
        }

        // 탁송일정은 3사 모두 'YYYY-MM-DD HH:MM'. 시간이 없으면 00:00을 붙여요.
        static string DispatchSchedule(string vendor, string[] row)
        {
            string value;
            if (vendor == "A")
            {
                string date = ScheduleDateTime(Str(row, 10)), time = ScheduleTime(Str(row, 11));
                value = time.Length > 0 ? (date.Length > 0 ? date.Substring(0, Math.Min(10, date.Length)) + " " + time : time) : date;
            }
            else value = ScheduleDateTime(Str(row, vendor == "B" ? 2 : 3));
            return DayRe.IsMatch(value) ? value + " 00:00" : value;
        }

        // ───────────── 업체 파일 ─────────────
        static void LayoutWarnings(string sheetName, string vendor, List<Record> list, int first, List<string> output)
        {
            int sn = 0, sb = 0, fn = 0, fb = 0, cn = 0, cb = 0;
            for (int i = first; i < list.Count; i++)
            {
                var r = list[i];
                string s = (r.Schedule ?? "").Trim();
                if (s.Length > 0) { sn++; if (!Regex.IsMatch(s, @"^\d{4}-\d{2}-\d{2}(?: \d{2}:\d{2})?$|^\d{2}:\d{2}$")) sb++; }
                if ((r.FeeRaw ?? "").Trim().Length > 0) { fn++; if (!r.HasFee || r.Fee < 0) fb++; }
                if (vendor == "C" && r.CarrierFlag.Length > 0) { cn++; if (r.CarrierFlag != "Y" && r.CarrierFlag != "N") cb++; }
            }
            string sc = vendor == "A" ? "K·L" : vendor == "B" ? "C" : "D";
            string fc = vendor == "A" ? "AP" : vendor == "B" ? "U" : "S";
            const string fmt = "{0} 시트: {1}({2}열) {3}건 중 {4}건이 예상한 형식이 아니에요. 업체 양식이 바뀌었는지 확인해 주세요.";
            if (sb > 0 && sb * 2 > sn) output.Add(string.Format(fmt, sheetName, "탁송일정", sc, sn, sb));
            if (fb > 0 && fb * 2 > fn) output.Add(string.Format(fmt, sheetName, "탁송비용", fc, fn, fb));
            if (vendor == "C" && cb > 0 && cb * 2 > cn) output.Add(string.Format(fmt, sheetName, "캐리어 구분", "J", cn, cb));
        }

        static string Get(string[] row, Dictionary<string, int> header, string key) =>
            header.TryGetValue(HeaderKey(key), out int j) ? Clean(Str(row, j)) : "";

        public static VendorFile ReadSheets(List<Sheet> sheets, string name)
        {
            var f = new VendorFile { Name = name };
            foreach (var sheet in sheets)
            {
                Dictionary<string, int> header = null;
                string vendor = null;
                int hi = -1;
                for (int i = 0; i < Math.Min(30, sheet.Rows.Count); i++)
                {
                    var h = new Dictionary<string, int>();
                    var row = sheet.Rows[i];
                    for (int j = 0; j < row.Length; j++) { string k = HeaderKey(row[j]); if (!h.ContainsKey(k)) h[k] = j; }
                    bool Has(params string[] keys) => keys.All(k => h.ContainsKey(HeaderKey(k)));
                    if (Has("출발지 차량번호", "운행상태", "출발지 주소(현재차량 상세위치)")) vendor = "C";
                    else if (Has("차량번호", "상태", "주유/부대비용 총액")) vendor = "A";
                    else if (Has("차량번호", "상태", "주유비")) vendor = "B";
                    else continue;
                    header = h; hi = i; break;
                }
                if (header == null) continue;
                if (sheet.Rows.Count - hi > 100001) throw new InvalidOperationException("한 시트는 100,000행까지 지원해요.");
                f.Sheets.Add(sheet.Name);
                int first = f.Records.Count;
                bool isA = vendor == "A", isB = vendor == "B", isC = vendor == "C";
                for (int i = hi + 1; i < sheet.Rows.Count; i++)
                {
                    var row = sheet.Rows[i];
                    string p = Plate(Get(row, header, isC ? "출발지 차량번호" : "차량번호"));
                    if (!Valid(p))
                    {
                        if (row.Any(v => Clean(v).Length > 0)) f.Ignored++;
                        continue;
                    }
                    var r = new Record
                    {
                        Plate = p, Vendor = vendor,
                        State = Get(row, header, isC ? "운행상태" : "상태"),
                        RawCost = isC ? "" : Get(row, header, isA ? "주유/부대비용 총액" : "주유비"),
                    };
                    if (isC) r.HasCost = false;
                    else if (isA && r.RawCost.Trim().Length == 0) { r.HasCost = true; r.Cost = 0; }
                    else { r.HasCost = Money(r.RawCost, out double c); r.Cost = c; }
                    r.Schedule = DispatchSchedule(vendor, row);
                    r.FeeRaw = Str(row, isA ? 41 : isB ? 20 : 18);
                    r.HasFee = Money(r.FeeRaw, out double fee); r.Fee = fee;
                    r.CarrierFlag = isC ? Str(row, 9).Trim().ToUpperInvariant() : "";
                    r.Origin = Get(row, header, isC ? "출발지 주소(현재차량 상세위치)" : isA ? "출발지 주소" : "출발지");
                    r.DispatchDate = DateText(Str(row, isA ? 10 : isB ? 2 : 3));
                    r.File = name; r.SheetName = sheet.Name; r.Row = i + 1;
                    f.Records.Add(r);
                }
                LayoutWarnings(sheet.Name, vendor, f.Records, first, f.Warnings);
            }
            if (f.Sheets.Count == 0) throw new InvalidOperationException("지원하는 A·B·C 양식을 찾지 못했어요. 원래 제목 행이 있는 .xlsx 파일을 첨부해 주세요.");
            return f;
        }

        public static string VendorsOf(VendorFile f)
        {
            var s = new SortedSet<string>(f.Records.Select(r => VendorName(r.Vendor)), StringComparer.Ordinal);
            return s.Count > 0 ? string.Join("·", s) : "기록 없음";
        }

        // ───────────── 조회 ─────────────
        // 같은 차량의 기록 순서: 탁송일자 최신 → 나중에 불러온 파일·아래쪽 행. 날짜가 없는 건은 뒤로.
        static List<int> Rank(List<Record> all)
        {
            var keys = all.Select(r => DayRe.IsMatch(r.DispatchDate ?? "") ? r.DispatchDate : "").ToArray();
            var idx = Enumerable.Range(0, all.Count).ToList();
            idx.Sort((a, b) => { int d = string.CompareOrdinal(keys[b], keys[a]); return d != 0 ? d : b - a; });
            return idx;
        }

        static Record LatestRentok(List<Record> all) => all == null ? null : Rank(all).Select(i => all[i]).FirstOrDefault(r => r.Vendor == "C");

        static List<Candidate> Candidates(List<Record> all, List<int> ranked, bool fee)
        {
            var list = new List<Candidate>();
            foreach (int i in ranked)
            {
                var r = all[i];
                var c = new Candidate();
                if (fee)
                {
                    if (!r.HasFee || r.Fee < 0) continue;
                    c.Number = r.Fee; c.Text = r.Fee.ToString("R", Inv);
                }
                else
                {
                    if (string.IsNullOrWhiteSpace(r.Schedule)) continue;
                    c.Text = r.Schedule;
                }
                c.Id = i; c.Vendor = r.Vendor;
                c.Source = $"{r.File} / {r.SheetName} / {r.Row}행";
                c.State = NormalizeState(r.State);
                list.Add(c);
            }
            return list;
        }

        // 기록 한 건으로 상태·업체·출발지·비용 구분 칸을 만들어요. 캐리어 구분은 렌톡 기록에서 읽어요.
        static void RecordView(Result v, Record selected, Record rentok)
        {
            string flag = rentok != null ? rentok.CarrierFlag : "";
            v.CarrierFlag = flag;
            v.CarrierType = rentok == null ? "—" : flag == "Y" ? "캐리어탁송" : flag == "N" ? "일반탁송" : "확인 필요";
            bool done = selected != null && Complete(selected);
            v.HasAmount = false; v.Amount = 0; v.Meaning = "";
            if (selected == null) v.Status = "missing";
            else if (!done) v.Status = "incomplete";
            else if (selected.Vendor == "C")
            {
                bool y = flag == "Y";
                v.Status = y ? "carrier" : "slack";
                v.Meaning = y ? "캐리어탁송 (문의 제외)" : MeaningOf("C");
            }
            else if (selected.HasCost)
            {
                v.Status = "confirmed"; v.HasAmount = true; v.Amount = Round10(selected.Cost); v.Meaning = MeaningOf(selected.Vendor);
            }
            else { v.Status = "cost"; v.Meaning = MeaningOf(selected.Vendor); }
            v.RawState = selected != null ? NormalizeState(selected.State) : "";
            v.Vendor = selected != null ? VendorName(selected.Vendor) : "";
            v.DispatchDate = selected?.DispatchDate ?? "";
            v.Origin = selected?.Origin ?? "";
            v.Jeju = selected != null && IsJeju(selected);
            v.Carrier = flag == "Y";
            v.CInquiry = done && selected.Vendor == "C" && flag != "Y";
            v.Sources = selected != null ? $"{selected.File} / {selected.SheetName} / {selected.Row}행" : "";
        }

        static void SetFee(Result r, Candidate c)
        {
            r.SelectedFeeId = c?.Id ?? -1;
            r.HasFee = c != null; r.Fee = c?.Number ?? 0;
            r.HasVat = c != null; r.Vat = c != null ? VatOf(c.Number) : 0;
        }

        public static bool UseCandidate(Result result, bool schedule, int id)
        {
            var chosen = (schedule ? result.ScheduleCandidates : result.FeeCandidates).FirstOrDefault(c => c.Id == id);
            if (chosen == null) return false;
            if (schedule)
            {
                result.SelectedScheduleId = chosen.Id;
                result.Schedule = chosen.Text;
                result.ScheduleConflict = false;
                SetFee(result, result.FeeCandidates.FirstOrDefault(c => c.Id == chosen.Id));
                result.FeeConflict = false;
            }
            else
            {
                SetFee(result, chosen);
                result.FeeConflict = false;
            }
            // 고른 기록으로 조회 상태·업체·출발지·비용 구분 등 나머지 칸도 바꿔요.
            if (result.Records != null && chosen.Id >= 0 && chosen.Id < result.Records.Count)
            {
                var record = result.Records[chosen.Id];
                var view = new Result();
                RecordView(view, record, record.Vendor == "C" ? record : LatestRentok(result.Records));
                if (result.SlackReviewed && view.CInquiry)
                {
                    view.HasAmount = result.HasSlackAmount; view.Amount = result.SlackAmount;
                    view.Status = view.HasAmount ? "confirmed" : "slack";
                    view.Meaning = "슬랙봇 확인";
                }
                else { result.SlackReviewed = false; result.SlackPending = false; }
                result.CopyViewFrom(view);
            }
            return true;
        }

        // 차량목록에 날짜·시간을 넣었으면 그 값을 탁송일정으로 써요.
        static void ApplyInputSchedule(Result result, string date, bool feeDiffers)
        {
            var list = result.ScheduleCandidates;
            var hit = list.FirstOrDefault(c => c.Text == date)
                ?? list.FirstOrDefault(c => c.Text.Length >= 10 && date.Length >= 10 && c.Text.Substring(0, 10) == date.Substring(0, 10));
            if (hit != null && result.ScheduleConflict) UseCandidate(result, true, hit.Id);
            else if (hit == null && result.ScheduleConflict)
            {
                result.ScheduleConflict = false; result.SelectedScheduleId = -1;
                result.FeeConflict = feeDiffers;
            }
            result.Schedule = date;
            result.ScheduleFromInput = true;
            result.ScheduleMismatch = list.Count > 0 && !list.Any(c => c.Text == date);
            if (!result.ScheduleConflict && !result.FeeConflict) result.Records = null;
        }

        public static List<Result> Lookup(List<Vehicle> input, List<VendorFile> files)
        {
            var source = new Dictionary<string, List<Record>>();
            foreach (var r in files.SelectMany(f => f.Records))
            {
                if (!source.TryGetValue(r.Plate, out var l)) source[r.Plate] = l = new List<Record>();
                l.Add(r);
            }
            var counts = input.GroupBy(v => v.Plate).ToDictionary(g => g.Key, g => g.Count());

            var results = new List<Result>();
            foreach (var v in input)
            {
                if (!source.TryGetValue(v.Plate, out var all)) all = new List<Record>();
                var ranked = Rank(all);
                var selected = ranked.Count > 0 ? all[ranked[0]] : null;
                var rentok = ranked.Select(i => all[i]).FirstOrDefault(x => x.Vendor == "C");

                var r = new Result { Id = v.Id, Plate = v.Plate, Date = v.Date, Raw = v.Raw };
                RecordView(r, selected, rentok);
                r.ScheduleCandidates = Candidates(all, ranked, false);
                r.FeeCandidates = Candidates(all, ranked, true);
                r.ScheduleConflict = r.ScheduleCandidates.Select(c => c.Text).Distinct().Count() > 1;
                bool feeDiffers = r.FeeCandidates.Select(c => c.Text).Distinct().Count() > 1;
                r.FeeConflict = !r.ScheduleConflict && feeDiffers;
                var cs = r.ScheduleConflict ? null : r.ScheduleCandidates.FirstOrDefault();
                var cf = feeDiffers ? null : r.FeeCandidates.FirstOrDefault();
                r.Schedule = cs?.Text ?? "";
                r.SelectedScheduleId = cs?.Id ?? -1;
                SetFee(r, cf);
                r.InputDuplicate = counts[v.Plate] > 1;
                r.MatchedCount = all.Count;
                r.Records = r.ScheduleConflict || feeDiffers ? all : null;
                if (v.Date.Length > 0) ApplyInputSchedule(r, v.Date, feeDiffers);
                results.Add(r);
            }
            return results;
        }

        // 같은 차량번호는 한 번만: 처음 나온 순서, 마지막 값
        public static List<Result> Unique(IEnumerable<Result> rows)
        {
            var order = new List<string>();
            var map = new Dictionary<string, Result>();
            foreach (var r in rows)
            {
                if (!map.ContainsKey(r.Plate)) order.Add(r.Plate);
                map[r.Plate] = r;
            }
            return order.Select(p => map[p]).ToList();
        }

        // ───────────── 표시 ─────────────
        public static bool InProgress(Result r) => r.Status == "incomplete" && (r.RawState == "탁송 중" || r.RawState == "배정완료");
        public static bool Unresolved(Result r) => r.ScheduleConflict || r.FeeConflict;

        public static string StatusLabel(Result r)
        {
            if (r.SlackPending) return "확인 중";
            if (InProgress(r)) return "진행 중";
            switch (r.Status)
            {
                case "confirmed": return "금액 확인";
                case "missing": return "미조회";
                case "incomplete": return "완료 건 없음";
                case "duplicate": return "완료 중복";
                case "cost": return "비용 확인";
                case "slack": return "슬랙봇 문의";
                case "carrier": return "캐리어탁송 · 문의 제외";
                default: return r.Status;
            }
        }

        // 필터: all confirmed missing progress jeju carrier slack slack-replies review
        public static bool Includes(Result r, string f)
        {
            switch (f)
            {
                case "all": return true;
                case "confirmed": return r.Status == "confirmed";
                case "missing": return r.Status == "missing";
                case "progress": return InProgress(r);
                case "jeju": return r.Jeju;
                case "carrier": return r.Carrier;
                case "slack": return r.CInquiry && !r.Jeju && (!r.SlackReviewed || r.SlackPending);
                case "slack-replies": return r.SlackReviewed;
                case "review":
                    return (r.Status != "confirmed" && r.Status != "carrier") || r.InputDuplicate || r.CarrierType == "확인 필요" || Unresolved(r);
                default: return false;
            }
        }

        public static string Notes(Result r)
        {
            var n = new List<string>();
            if (r.InputDuplicate) n.Add("입력 중복");
            if (r.Jeju) n.Add("제주 출발");
            if (r.Carrier) n.Add("캐리어탁송");
            else if (r.CarrierType == "확인 필요") n.Add("캐리어 여부 확인 필요");
            if (r.CInquiry) n.Add("렌톡 문의");
            if (r.ScheduleConflict) n.Add("일정 중첩 · 선택 필요");
            if (r.ScheduleMismatch) n.Add("업체 일정과 다름");
            if (r.FeeConflict) n.Add("탁송비용 중첩 · 선택 필요");
            return string.Join(" · ", n);
        }

        public static readonly string[] Headers =
        {
            "탁송일정", "차량번호", "주유비용/충전비용(원)", "탁송비용(원)", "부가세(원)", "비용 구분",
            "조회 상태", "입력 일시", "업체", "탁송 구분", "출발지", "메모", "원본 위치",
        };

        // 숫자 칸은 double로 돌려줘요 (없으면 null).
        public static object[] Values(Result r) => new object[]
        {
            r.Schedule, r.Plate, r.SlackPending ? "확인 중" : r.HasAmount ? (object)r.Amount : null,
            r.HasFee ? (object)r.Fee : null, r.HasVat ? (object)r.Vat : null, r.Meaning, StatusLabel(r), r.Date, r.Vendor,
            r.CarrierType, r.Origin, Notes(r), r.Sources,
        };

        public static string Plain(object v) => v == null ? "" : v is double d ? d.ToString("R", Inv) : v.ToString();

        // 자체 시험에서 WorkTool 원본 결과와 전 항목을 비교할 때 써요.
        public static string TextExport(List<Result> rows)
        {
            var sb = new StringBuilder("\uFEFF");
            sb.Append(string.Join("\t", Headers));
            foreach (var r in Unique(rows))
                sb.Append("\r\n").Append(string.Join("\t", Values(r).Select(v => Regex.Replace(Plain(v), @"[\t\r\n]", " "))));
            return sb.ToString();
        }

        // ───────────── 슬랙봇 답변 ─────────────
        // 반환: 0 = 형식 오류, 1 = 금액, 2 = 확인 중
        static int SlackSingleValue(string value, out double amount)
        {
            amount = 0;
            string token = Regex.Replace(value.Trim(), @"\s*(?:입니다|이에요|예요)\.?$", "").Trim();
            if (Regex.Replace(token, @"\s+", "") == "확인중") return 2;
            if (token.ToUpperInvariant() == "X" || token == "없음") return 1;
            var ko = Regex.Match(Regex.Replace(token, @"\s", ""), "^(?:([0-9]+)만)?(?:([0-9])천)?([0-9]+)?원?$");
            if (ko.Success && (ko.Groups[1].Success || ko.Groups[2].Success))   // "1만5천원", "5천원"
            {
                double sum = (ko.Groups[1].Success ? double.Parse(ko.Groups[1].Value) * 10000 : 0)
                    + (ko.Groups[2].Success ? double.Parse(ko.Groups[2].Value) * 1000 : 0)
                    + (ko.Groups[3].Success ? double.Parse(ko.Groups[3].Value) : 0);
                amount = Round10(sum);
                return 1;
            }
            var m = Regex.Match(token, @"^(?:₩\s*)?(?<number>[0-9]+|[0-9]{1,3}(?<separator>[,.])[0-9]{3}(?:\k<separator>[0-9]{3})*)\s*원?$");
            if (!m.Success) return 0;
            if (!double.TryParse(Regex.Replace(m.Groups["number"].Value, "[,.]", ""), NumberStyles.None, Inv, out double n) || n > 9007199254740991.0) return 0;
            amount = Round10(n);
            return 1;
        }

        // "1,000 / 2,000 = 3,000"처럼 여러 금액이 오면 = 뒤 합계를 써요.
        public static int SlackValue(string value, out double amount)
        {
            amount = 0;
            string[] sides = value.Split('=');
            if (sides.Length == 1) return SlackSingleValue(value, out amount);
            if (sides.Length != 2) return 0;
            string[] parts = sides[0].Split('/');
            if (parts.Length < 2) return 0;
            foreach (string part in parts)
                if (SlackSingleValue(part, out _) != 1) return 0;
            return SlackSingleValue(sides[1], out amount) == 1 ? 1 : 0;
        }

        public static SlackOutcome ApplySlackReplies(string text, List<Result> rows)
        {
            var eligible = rows.Where(r => r.CInquiry).GroupBy(r => r.Plate).ToDictionary(g => g.Key, g => g.ToList());
            var kinds = new Dictionary<string, int>();
            var amounts = new Dictionary<string, double>();
            var order = new List<string>();
            var conflicts = new HashSet<string>();
            var issues = new List<string>();
            string[] lines = Regex.Split(text ?? "", "\r\n|\r|\n");
            for (int index = 0; index < lines.Length; index++)
            {
                string line = lines[index].Trim().Normalize(NormalizationForm.FormKC);
                if (line.Length == 0) continue;
                line = Regex.Replace(line, @"^(?:[-*•·▶►▪◦]\s*|\(?[0-9]{1,2}[.)]\s+)", "").Trim();   // 글머리·번호 목록
                // "차량번호 - 값", "차량번호: 값", "차량번호 → 값", "차량번호 값"
                var split = Regex.Match(line, @"^((?:[가-힣]{2}\s*)?[0-9]{2,3}\s*[가-힣]\s*[0-9]{4})\s*(?:[-–—−:：→]|=>|->)?\s*(.+)$");
                string key = split.Success ? Plate(split.Groups[1].Value) : "";
                double amount = 0;
                int kind = split.Success ? SlackValue(split.Groups[2].Value, out amount) : 0;
                if (!Valid(key) || kind == 0) { issues.Add($"{index + 1}줄: 차량번호와 값 형식을 확인해 주세요."); continue; }
                if (!eligible.ContainsKey(key)) { issues.Add($"{index + 1}줄: {key}은(는) 현재 슬랙봇 확인 대상이 아니에요."); continue; }
                if (kinds.TryGetValue(key, out int pk))
                {
                    bool same = pk == kind && (kind == 2 || amounts[key] == amount);
                    if (!same)
                    {
                        if (!conflicts.Contains(key)) issues.Add(key + ": 서로 다른 값이 있어 반영하지 않았어요.");
                        conflicts.Add(key);
                    }
                }
                else { kinds[key] = kind; amounts[key] = amount; order.Add(key); }
            }
            int applied = 0;
            foreach (string key in order)
            {
                if (conflicts.Contains(key)) continue;
                bool pending = kinds[key] == 2;
                foreach (var r in eligible[key])
                {
                    r.SlackPending = pending;
                    r.SlackReviewed = true;
                    r.HasAmount = !pending; r.Amount = pending ? 0 : amounts[key];
                    r.HasSlackAmount = !pending; r.SlackAmount = r.Amount;
                    r.Status = pending ? "slack" : "confirmed";
                    r.Meaning = "슬랙봇 확인";
                }
                applied++;
            }
            return new SlackOutcome { Applied = applied, Issues = issues };
        }

        // 합계: 같은 차량번호는 한 번만 더해요. 확인 중·빈칸은 빼요.
        public static (int Count, double Amount, double Fee, double Vat) Totals(IEnumerable<Result> rows)
        {
            var list = Unique(rows);
            return (list.Count,
                list.Where(r => r.HasAmount && !r.SlackPending).Sum(r => r.Amount),
                list.Where(r => r.HasFee && !Unresolved(r)).Sum(r => r.Fee),
                list.Where(r => r.HasVat && !Unresolved(r)).Sum(r => r.Vat));
        }

        // 표 복사: 머리글 + 줄마다 탭 구분 (엑셀·슬랙에 그대로 붙여넣기). 숫자는 쉼표 없이.
        public static string TableText(List<Result> rows) => TextExport(rows).TrimStart('\uFEFF');

        // 렌톡 문의 목록 복사 (제주 출발·캐리어탁송은 이미 빠져 있어요)
        public static string InquiryText(List<Result> rows) => "[일반차량]\n" + string.Join("\n", rows.Select(r => r.Plate));
    }
}

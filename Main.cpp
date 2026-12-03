// 탁송체크 (C++/CLI WinForms, .NET Framework 4.8)
// WorkTool 탁송체크(dispatch.js) 규칙을 그대로 옮긴 Windows 프로그램이에요.

#include "Crypto.h"
#include "XlsxIO.h"
#include "Rules.h"
#include "MainForm.h"

namespace Delivery {

// HanaDelivery --selftest <fixtures 폴더> <결과 폴더>
// tests/expected_export.txt는 WorkTool 원본 JS 규칙으로 만든 기대 결과예요.
ref class SelfTest abstract sealed {
    static List<String^>^ failures;
    static StringBuilder^ log;

    static void Expect(bool ok, String^ what) {
        log->AppendLine((ok ? L"ok   " : L"FAIL ") + what);
        if (!ok) failures->Add(what);
    }
    static void Eq(Object^ actual, Object^ expected, String^ what) {
        bool ok = Object::Equals(actual, expected);
        Expect(ok, ok ? what : String::Format(L"{0} (값 {1}, 기대 {2})", what, actual, expected));
    }
    static Result^ Find(List<Result^>^ rows, String^ plate, String^ date) {
        for each (Result^ r in rows) if (String::Equals(r->Plate, plate) && String::Equals(r->Date, date)) return r;
        return nullptr;
    }

public:
    static int Run(String^ dir, String^ outDir) {
        failures = gcnew List<String^>();
        log = gcnew StringBuilder();
        Directory::CreateDirectory(outDir);
        try {
            Eq(Rules::Plate(L"12ㄴㅏ3456"), L"12나3456", L"차량번호 자모 합치기");
            Eq(Rules::Plate(L" 서울12 가 3456 "), L"서울12가3456", L"차량번호 공백 정리");
            Eq(Rules::ScheduleDateTime(L"2026. 11. 3. 오후 2:20"), L"2026-11-03 14:20", L"일정: 오후 표기");
            Eq(Rules::ScheduleTime(L"14시 20분"), L"14:20", L"시간: 14시 20분");
            Eq(Rules::Round10(12345), 12350.0, L"10원 반올림");

            // 암호 파일
            array<Byte>^ enc = File::ReadAllBytes(Path::Combine(dir, L"a_hanbit_encrypted.xlsx"));
            Expect(OfficeCrypto::IsEncrypted(enc), L"암호 파일 알아보기");
            bool rejected = false;
            try { OfficeCrypto::Decrypt(enc, L"incorrect"); } catch (WrongPasswordException^) { rejected = true; }
            Expect(rejected, L"틀린 암호 거절");
            array<Byte>^ a = OfficeCrypto::Decrypt(enc, L"fixture-password");

            List<VendorFile^>^ files = gcnew List<VendorFile^>();
            files->Add(Rules::ReadSheets(XlsxReader::Read(a, 100100), L"a.xlsx"));
            files->Add(Rules::ReadSheets(XlsxReader::Read(File::ReadAllBytes(Path::Combine(dir, L"b_openmile.xlsx")), 100100), L"b.xlsx"));
            files->Add(Rules::ReadSheets(XlsxReader::Read(File::ReadAllBytes(Path::Combine(dir, L"c_rentok.xlsx")), 100100), L"c.xlsx"));
            Eq(files[0]->Records->Count, 1, L"한빛(암호) 기록 수");
            Eq(files[1]->Records->Count, 5, L"오픈마일 기록 수");
            Eq(files[1]->Ignored, 1, L"오픈마일 건너뛴 줄");
            Eq(files[2]->Records->Count, 3, L"렌톡 기록 수");
            Eq(Rules::VendorsOf(files[2]), L"렌톡", L"렌톡 양식 인식");

            ParsedInput^ p = Rules::ParseInput(L"123가4567\n12나3456\n34다5678\n90바1111\n22아3333\n56라7890\n78마1234\n44자5555\n11사2222\n2026-11-20 08:00  90바1111\n12ㄴㅏ3456\n잘못된줄");
            Eq(p->Vehicles->Count, 11, L"차량 수");
            Eq(p->Invalid->Count, 1, L"형식 오류 줄");
            Eq(p->Duplicates, 2, L"입력 중복");

            List<Result^>^ rs = Rules::Lookup(p->Vehicles, files);
            Result^ r = Find(rs, L"123가4567", L"");
            Eq(r->Status, L"confirmed", L"한빛 금액 확인"); Eq(r->Amount, 35000.0, L"한빛 금액 반올림");
            Eq(r->Schedule, L"2026-11-25 10:00", L"한빛 일정 K+L"); Eq(r->Vat, 5000.0, L"한빛 부가세");
            r = Find(rs, L"12나3456", L"");
            Eq(r->Schedule, L"2026-11-24 09:30", L"오픈마일 엑셀 날짜 일정"); Eq(r->Amount, 12350.0, L"오픈마일 금액");
            r = Find(rs, L"34다5678", L"");
            Eq(Rules::StatusLabel(r), L"진행 중", L"진행 중 판정");
            r = Find(rs, L"90바1111", L"");
            Expect(r->ScheduleConflict && Rules::Unresolved(r), L"일정 중첩 판정");
            Eq(r->ScheduleCandidates->Count, 2, L"일정 후보 수");
            Rules::UseCandidate(r, true, r->ScheduleCandidates[1]->Id);
            Eq(r->Schedule, L"2026-11-20 08:00", L"일정 고르기"); Eq(r->Amount, 5000.0, L"고른 기록의 금액"); Eq(r->Fee, 30000.0, L"고른 기록의 탁송비용");
            Expect(!Rules::Unresolved(r), L"고른 뒤 선택 완료");
            r = Find(rs, L"90바1111", L"2026-11-20 08:00");
            Expect(!r->ScheduleConflict && r->Amount == 5000.0, L"입력 일시로 일정 자동 선택");
            r = Find(rs, L"56라7890", L"");
            Expect(r->Jeju && r->CInquiry && String::Equals(r->Status, L"slack"), L"렌톡 제주 문의");
            Eq(Rules::StatusLabel(Find(rs, L"78마1234", L"")), L"캐리어탁송 · 문의 제외", L"캐리어탁송");
            Eq(Find(rs, L"44자5555", L"")->CarrierType, L"확인 필요", L"캐리어 여부 확인 필요");
            Eq(Find(rs, L"11사2222", L"")->Status, L"missing", L"미조회");

            List<Result^>^ slack = gcnew List<Result^>();
            for each (Result^ x in rs) if (Rules::Includes(x, L"slack")) slack->Add(x);
            Eq(Rules::GroupedText(Rules::Unique(slack)), L"[제주도출발차량]\n56라7890\n\n[일반차량]\n44자5555", L"렌톡 문의 복사 형식");

            SlackOutcome^ o = Rules::ApplySlackReplies(L"56라7890 - 15,000\n44자5555 - 확인중\n99하9999 - 1000", rs);
            Eq(o->Applied, 2, L"슬랙 답변 반영 수"); Eq(o->Issues->Count, 1, L"슬랙 답변 확인할 줄");
            Eq(Find(rs, L"56라7890", L"")->Amount, 15000.0, L"슬랙 답변 금액");
            Eq(Rules::StatusLabel(Find(rs, L"44자5555", L"")), L"확인 중", L"슬랙 확인 중");

            array<Byte>^ want = File::ReadAllBytes(Path::Combine(Path::GetDirectoryName(dir->TrimEnd(L'\\', L'/')), L"expected_export.txt"));
            String^ expected = (gcnew UTF8Encoding(false))->GetString(want);
            String^ actual = Rules::TextExport(rs);
            File::WriteAllText(Path::Combine(outDir, L"actual_export.txt"), actual, gcnew UTF8Encoding(false));
            Eq(actual, expected, L"TXT 내보내기가 WorkTool 원본과 같음");

            String^ xlsx = Path::Combine(outDir, L"탁송조회_시험.xlsx");
            MainForm::WriteXlsx(xlsx, rs);
            List<Sheet^>^ back = XlsxReader::Read(File::ReadAllBytes(xlsx), 100100);
            Eq(back[0]->Name, L"탁송조회", L"엑셀 시트 이름");
            Eq(back[0]->Rows->Count, Rules::Unique(rs)->Count + 1, L"엑셀 줄 수");
            Eq(back[0]->Rows[0][2], L"주유비용/충전비용(원)", L"엑셀 머리글");
            Eq(back[0]->Rows[1][2], L"35000", L"엑셀 금액 숫자");
        } catch (Exception^ ex) {
            Expect(false, L"예외: " + ex->ToString());
        }
        log->AppendLine(String::Format(L"실패 {0}건", failures->Count));
        File::WriteAllText(Path::Combine(outDir, L"selftest.log"), log->ToString(), gcnew UTF8Encoding(false));
        return failures->Count;
    }
};

ref class Crash abstract sealed {
public:
    static void OnThreadException(Object^, System::Threading::ThreadExceptionEventArgs^ e) {
        MessageBox::Show(L"예상하지 못한 오류가 났어요.\r\n" + e->Exception->Message, L"탁송체크", MessageBoxButtons::OK, MessageBoxIcon::Error);
    }
};

} // namespace Delivery

[System::STAThread]
int main(array<System::String^>^ args) {
    if (args->Length >= 3 && System::String::Equals(args[0], L"--selftest"))
        return Delivery::SelfTest::Run(args[1], args[2]);
    System::Windows::Forms::Application::EnableVisualStyles();
    System::Windows::Forms::Application::SetCompatibleTextRenderingDefault(false);
    System::Windows::Forms::Application::ThreadException += gcnew System::Threading::ThreadExceptionEventHandler(&Delivery::Crash::OnThreadException);
    System::Windows::Forms::Application::Run(gcnew Delivery::MainForm());
    return 0;
}

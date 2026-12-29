// DeliveryCheck --selftest <fixtures 폴더> <결과 폴더>
// tests/expected_export.txt는 WorkTool 원본 JS 규칙으로 만든 기대 결과예요. 실패 건수를 종료 코드로 돌려줘요.
using System;
using System.Collections.Generic;
using System.IO;
using System.Linq;
using System.Text;

namespace DeliveryCheck
{
    static class SelfTest
    {
        static readonly StringBuilder Log = new StringBuilder();
        static int failures;

        static void Expect(bool ok, string what)
        {
            Log.AppendLine((ok ? "ok   " : "FAIL ") + what);
            if (!ok) failures++;
        }
        static void Eq(object actual, object expected, string what)
        {
            bool ok = Equals(actual, expected);
            Expect(ok, ok ? what : $"{what} (값 {actual}, 기대 {expected})");
        }
        static Result Find(List<Result> rows, string plate, string date = "") => rows.First(r => r.Plate == plate && r.Date == date);

        public static int Run(string dir, string outDir)
        {
            Directory.CreateDirectory(outDir);
            try
            {
                Eq(Rules.Plate("12ㄴㅏ3456"), "12나3456", "차량번호 자모 합치기");
                Eq(Rules.Plate(" 서울12 가 3456 "), "서울12가3456", "차량번호 공백 정리");
                Eq(Rules.ScheduleDateTime("2026. 11. 3. 오후 2:20"), "2026-11-03 14:20", "일정: 오후 표기");
                Eq(Rules.ScheduleTime("14시 20분"), "14:20", "시간: 14시 20분");
                Eq(Rules.Round10(12345), 12350.0, "10원 반올림");

                // 암호 파일
                byte[] enc = File.ReadAllBytes(Path.Combine(dir, "a_hanbit_encrypted.xlsx"));
                Expect(OfficeCrypto.IsEncrypted(enc), "암호 파일 알아보기");
                bool rejected = false;
                try { OfficeCrypto.Decrypt(enc, "incorrect"); } catch (WrongPasswordException) { rejected = true; }
                Expect(rejected, "틀린 암호 거절");
                byte[] a = OfficeCrypto.Decrypt(enc, "fixture-password");

                var files = new List<VendorFile>
                {
                    Rules.ReadSheets(XlsxReader.Read(a, 100100), "a.xlsx"),
                    Rules.ReadSheets(XlsxReader.Read(File.ReadAllBytes(Path.Combine(dir, "b_openmile.xlsx")), 100100), "b.xlsx"),
                    Rules.ReadSheets(XlsxReader.Read(File.ReadAllBytes(Path.Combine(dir, "c_rentok.xlsx")), 100100), "c.xlsx"),
                };
                Eq(files[0].Records.Count, 1, "한빛(암호) 기록 수");
                Eq(files[1].Records.Count, 5, "오픈마일 기록 수");
                Eq(files[1].Ignored, 1, "오픈마일 건너뛴 줄");
                Eq(files[2].Records.Count, 3, "렌톡 기록 수");
                Eq(Rules.VendorsOf(files[2]), "렌톡", "렌톡 양식 인식");

                var p = Rules.ParseInput("123가4567\n12나3456\n34다5678\n90바1111\n22아3333\n56라7890\n78마1234\n44자5555\n11사2222\n2026-11-20 08:00  90바1111\n12ㄴㅏ3456\n잘못된줄");
                Eq(p.Vehicles.Count, 11, "차량 수");
                Eq(p.Invalid.Count, 1, "형식 오류 줄");
                Eq(p.Duplicates, 2, "입력 중복");

                var rs = Rules.Lookup(p.Vehicles, files);
                var r = Find(rs, "123가4567");
                Eq(r.Status, "confirmed", "한빛 금액 확인"); Eq(r.Amount, 35000.0, "한빛 금액 반올림");
                Eq(r.Schedule, "2026-11-25 10:00", "한빛 일정 K+L"); Eq(r.Vat, 5000.0, "한빛 부가세");
                r = Find(rs, "12나3456");
                Eq(r.Schedule, "2026-11-24 09:30", "오픈마일 엑셀 날짜 일정"); Eq(r.Amount, 12350.0, "오픈마일 금액");
                Eq(Rules.StatusLabel(Find(rs, "34다5678")), "진행 중", "진행 중 판정");
                r = Find(rs, "90바1111");
                Expect(r.ScheduleConflict && Rules.Unresolved(r), "일정 중첩 판정");
                Eq(r.ScheduleCandidates.Count, 2, "일정 후보 수");
                Rules.UseCandidate(r, true, r.ScheduleCandidates[1].Id);
                Eq(r.Schedule, "2026-11-20 08:00", "일정 고르기"); Eq(r.Amount, 5000.0, "고른 기록의 금액"); Eq(r.Fee, 30000.0, "고른 기록의 탁송비용");
                Expect(!Rules.Unresolved(r), "고른 뒤 선택 완료");
                r = Find(rs, "90바1111", "2026-11-20 08:00");
                Expect(!r.ScheduleConflict && r.Amount == 5000.0, "입력 일시로 일정 자동 선택");
                r = Find(rs, "56라7890");
                Expect(Rules.Includes(r, "jeju") && !Rules.Includes(r, "slack"), "제주 출발 차량은 문의 목록에서 제외");
                Eq(Rules.StatusLabel(Find(rs, "78마1234")), "캐리어탁송 · 문의 제외", "캐리어탁송");
                Eq(Find(rs, "44자5555").CarrierType, "확인 필요", "캐리어 여부 확인 필요");
                Eq(Find(rs, "11사2222").Status, "missing", "미조회");

                var slack = Rules.Unique(rs.Where(x => Rules.Includes(x, "slack")));
                Eq(Rules.InquiryText(slack), "[일반차량]\n44자5555", "렌톡 문의 복사에서 제주 출발 차량 제외");

                var o = Rules.ApplySlackReplies("56라7890 - 10,000원 / 5,000원 = 15,000원\n44자5555 - 확인중\n99하9999 - 1000", rs);
                Eq(o.Applied, 2, "슬랙 답변 반영 수"); Eq(o.Issues.Count, 1, "슬랙 답변 확인할 줄");
                Eq(Find(rs, "56라7890").Amount, 15000.0, "여러 금액이 있는 슬랙 답변은 합계 반영");
                Eq(Rules.SlackValue("1,004 / 2,004 = 3,008원", out double slackAmount), 1, "합계 답변 인식");
                Eq(slackAmount, 3010.0, "전달된 합계만 10원 단위로 반올림");
                Eq(Rules.SlackValue("1,000 / 2,000", out slackAmount), 0, "합계가 빠진 여러 금액 답변");
                Eq(Rules.SlackValue("1,000 / 확인중 = 1,000", out slackAmount), 0, "확인 중인 항목이 있는 합계 답변");
                Eq(Rules.StatusLabel(Find(rs, "44자5555")), "확인 중", "슬랙 확인 중");

                var t = Rules.Totals(rs.Where(x => Rules.Includes(x, "confirmed")));
                Expect(t.Count == 4 && t.Amount == 35000 + 12350 + 5000 + 15000 && t.Fee == 50000 + 40000 + 30000 + 60000 && t.Vat == 18000, $"합계 (값 {t})");
                string table = Rules.TableText(rs.Take(2).ToList());
                Expect(table.StartsWith("탁송일정\t차량번호") && table.Split(new[] { "\r\n" }, StringSplitOptions.None).Length == 3 && table.Contains("\t35000\t50000\t5000\t"), "표 복사 형식");
                Eq(MainForm.MoneyText(Find(rs, "123가4567"), MainForm.CAmount, true), "35000", "Ctrl+C 복사: 주유비는 쉼표 없이 숫자만");
                Eq(MainForm.MoneyText(Find(rs, "123가4567"), MainForm.CFee, true) + "/" + MainForm.MoneyText(Find(rs, "123가4567"), MainForm.CVat, true), "50000/5000", "Ctrl+C 복사: 탁송비용·부가세도 숫자만");
                Eq(MainForm.MoneyText(Find(rs, "123가4567"), MainForm.CAmount, false), 35000.0.ToString("N0"), "화면 표시는 구분점 그대로");
                Eq(MainForm.MoneyText(Find(rs, "44자5555"), MainForm.CAmount, true), "확인 중", "Ctrl+C 복사: 확인 중인 칸은 글자 그대로");

                // 열 필터 (이 시점: 90바1111 첫 줄은 일정을 골랐고, 44자5555는 확인 중)
                Eq(string.Join("|", GridText.Values(rs, 10)), string.Join("|", rs.Select(x => GridText.FilterValue(x, 10)).Distinct().OrderBy(x => x == GridText.Blank ? 1 : 0).ThenBy(x => x, StringComparer.CurrentCulture)), "열 필터: 업체 값 목록 (빈칸은 맨 뒤)");
                Eq(GridText.FilterValue(Find(rs, "11사2222"), 10), GridText.Blank, "열 필터: 빈칸 값");
                var byVendor = new Dictionary<int, HashSet<string>> { [10] = new HashSet<string> { GridText.FilterValue(Find(rs, "123가4567"), 10) } };
                Expect(GridText.Passes(Find(rs, "123가4567"), byVendor) && !GridText.Passes(Find(rs, "11사2222"), byVendor), "열 필터: 고른 값만 통과");
                Expect(GridText.Passes(Find(rs, "11사2222"), byVendor, 10), "열 필터: 그 열을 빼고 보면 통과");
                byVendor[GridText.Status] = new HashSet<string> { "미조회" };
                Eq(rs.Count(x => GridText.Passes(x, byVendor)), 0, "열 필터: 여러 열은 모두 맞아야 통과");
                Eq(rs.Count(x => GridText.Passes(x, new Dictionary<int, HashSet<string>> { [GridText.Status] = new HashSet<string> { "미조회" } })), 1, "열 필터: 조회 상태 = 미조회");
                var doneRow = Find(rs, "123가4567");
                doneRow.Done = true;
                Eq(string.Join("|", GridText.Values(rs, GridText.Done)), "미완료|완료", "열 필터: 완료 열 값");
                Eq(rs.Count(x => GridText.Passes(x, new Dictionary<int, HashSet<string>> { [GridText.Done] = new HashSet<string> { "완료" } })), 1, "열 필터: 완료한 줄만");
                doneRow.Done = false;
                var money = GridText.Values(rs, GridText.Amount);
                Expect(money.IndexOf(5000.0.ToString("N0")) < money.IndexOf(12350.0.ToString("N0")) && money.IndexOf(12350.0.ToString("N0")) < money.IndexOf(35000.0.ToString("N0"))
                    && money.IndexOf(35000.0.ToString("N0")) < money.IndexOf("확인 중") && money[money.Count - 1] == GridText.Blank, "열 필터: 금액은 숫자 순서, 글자 다음에 빈칸 (" + string.Join("|", money) + ")");
                Eq(GridText.Text(Find(rs, "123가4567"), GridText.Plate) + "/" + GridText.Text(Find(rs, "123가4567"), GridText.Fee), "123가4567/" + 50000.0.ToString("N0"), "표 칸 글자");

                // 차량목록: 여러 가지 표기
                var lineCases = new (string Line, string Want)[]
                {
                    ("１２가３４５６", "12가3456"), ("1. 123가4567", "123가4567"), ("• 123가4567", "123가4567"),
                    ("123가4567 (렌트)", "123가4567"), ("홍길동123가4567", "123가4567"), ("2026.11.20 08:00 123가4567", "123가4567@2026-11-20 08:00"),
                    ("2026-11-20 08:00 123가4567", "123가4567@2026-11-20 08:00"), ("서울 12가 3456", "서울12가3456"), ("12가3456, 34나5678", "12가3456|34나5678"),
                    ("12ㄴㅏ3456", "12나3456"), ("탁송 목록", ""),
                };
                foreach (var c in lineCases)
                    Eq(string.Join("|", Rules.ParseInput(c.Line).Vehicles.Select(v => v.Plate + (v.Date.Length > 0 ? "@" + v.Date : ""))), c.Want, "차량목록: " + c.Line);

                // 업체 파일: 제목 공백·차량번호 공백·전각 숫자
                var spaced = Rules.ReadSheets(XlsxReader.Read(File.ReadAllBytes(Path.Combine(dir, "b_openmile_header_spaces.xlsx")), 100100), "b2.xlsx");
                Eq(string.Join(",", spaced.Records.Select(x => x.Plate + ":" + x.Cost)), "12나3456:12345,34다5678:5000", "업체 파일: 제목·차량번호 공백, 전각 숫자");

                // 탁송일자 표기 (최신 기록을 고를 때 써요)
                foreach (var d in new[] { "2026-11-24", "2026. 11. 24", "2026.11.24.", "2026년 11월 24일", "2026/11/24 09:30" })
                    Eq(Rules.DateText(d), "2026-11-24", "탁송일자: " + d);
                Eq(Rules.ScheduleDateTime("2026년 11월 24일 오전 9시 30분"), "2026-11-24 09:30", "탁송일정: 년월일 시분");

                // 슬랙 답변 표기
                foreach (var (line, want) in new[] { ("56라7890 - 15,000", 15000.0), ("56라7890: 15000", 15000.0), ("56라7890 15000원", 15000.0),
                    ("• 56라7890 - 15,000", 15000.0), ("56라 7890 - 15000", 15000.0), ("56라7890 - 15000원입니다", 15000.0), ("56라7890 - 없음", 0.0),
                    ("56라7890 - 1만5천원", 15000.0), ("56라7890 → 15,000", 15000.0), ("56라7890 - 1,000 / 2,000 = 3,000", 3000.0) })
                {
                    var one = new List<Result> { new Result { Plate = "56라7890", CInquiry = true, Status = "slack" } };
                    var res = Rules.ApplySlackReplies(line, one);
                    Expect(res.Applied == 1 && one[0].Amount == want, $"슬랙 답변: {line} (값 {one[0].Amount})");
                }
                var bad = new List<Result> { new Result { Plate = "56라7890", CInquiry = true, Status = "slack" } };
                Eq(Rules.ApplySlackReplies("56라7890 - 만원쯤", bad).Applied, 0, "슬랙 답변: 모르는 값은 반영하지 않음");

                string expected = new UTF8Encoding(false).GetString(File.ReadAllBytes(Path.Combine(Path.GetDirectoryName(dir.TrimEnd('\\', '/')), "expected_export.txt")));
                string actual = Rules.TextExport(rs);
                File.WriteAllText(Path.Combine(outDir, "actual_export.txt"), actual, new UTF8Encoding(false));
                Eq(actual, expected, "조회 결과가 WorkTool 원본과 같음 (전 항목 비교)");
            }
            catch (Exception ex) { Expect(false, "예외: " + ex); }
            Log.AppendLine($"실패 {failures}건");
            File.WriteAllText(Path.Combine(outDir, "selftest.log"), Log.ToString(), new UTF8Encoding(false));
            return failures;
        }
    }
}

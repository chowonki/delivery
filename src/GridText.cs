// 결과 표의 칸 글자와 열 필터 규칙 (화면 없이도 자체 시험을 할 수 있게 따로 둬요)
using System;
using System.Collections.Generic;
using System.Globalization;
using System.Linq;

namespace DeliveryCheck
{
    static class GridText
    {
        public const int Pick = 0, Done = 1, Schedule = 2, Plate = 3, Amount = 4, Fee = 5, Vat = 6, Status = 8;
        public const string Blank = "(빈칸)";

        // 금액 칸에 보이는 글자예요. plain이면 쉼표 없이 숫자만 돌려줘요 (복사용).
        public static string MoneyText(Result r, int column, bool plain)
        {
            string Num(bool has, double v) => !has ? "" : plain ? Rules.Plain(v) : v.ToString("N0");
            if (column == Amount) return r.SlackPending ? "확인 중" : Num(r.HasAmount, r.Amount);
            if (column == Fee) return r.ScheduleConflict ? "일정 선택 후 표시" : r.FeeConflict ? "탁송비용 중첩 · 선택 필요 ▾" : Num(r.HasFee, r.Fee);
            return r.ScheduleConflict || r.FeeConflict ? "" : Num(r.HasVat, r.Vat);
        }

        // 표의 한 칸에 보이는 글자 ('선택' 칸은 없어요)
        public static string Text(Result r, int column)
        {
            switch (column)
            {
                case Done: return r.Done ? "완료" : "미완료";
                case Schedule: return r.ScheduleConflict ? "중첩 일정 · 선택 필요 ▾" : r.Schedule ?? "";
                case Plate: return r.Plate ?? "";
                case Amount: case Fee: case Vat: return MoneyText(r, column, false);
                case 7: return r.Meaning ?? "";
                case Status: return Rules.StatusLabel(r) ?? "";
                case 9: return r.Date ?? "";
                case 10: return r.Vendor ?? "";
                case 11: return r.CarrierType ?? "";
                case 12: return r.Origin ?? "";
                case 13: return Rules.Notes(r);
                case 14: return r.Sources ?? "";
                default: return "";
            }
        }

        // 열 필터에서 쓰는 값: 빈칸은 "(빈칸)"으로 묶어요.
        public static string FilterValue(Result r, int column)
        {
            string s = Text(r, column);
            return s.Length == 0 ? Blank : s;
        }

        // 열마다 고른 값에 모두 맞는 줄인지 (except 열의 필터는 빼고 봐요)
        public static bool Passes(Result r, Dictionary<int, HashSet<string>> filters, int except = -1)
        {
            foreach (var f in filters)
                if (f.Key != except && !f.Value.Contains(FilterValue(r, f.Key))) return false;
            return true;
        }

        static bool Number(string s, out double n) =>
            double.TryParse(s.Replace(",", ""), NumberStyles.Float, CultureInfo.InvariantCulture, out n);

        // 고를 수 있는 값 목록: 숫자는 작은 것부터, 글자는 가나다순, 빈칸은 맨 뒤
        public static List<string> Values(IEnumerable<Result> rows, int column)
        {
            var list = new HashSet<string>(rows.Select(r => FilterValue(r, column))).ToList();
            list.Sort((a, b) =>
            {
                if (a == b) return 0;
                if (a == Blank) return 1;
                if (b == Blank) return -1;
                bool na = Number(a, out double x), nb = Number(b, out double y);
                if (na && nb) return x != y ? x.CompareTo(y) : string.CompareOrdinal(a, b);
                if (na != nb) return na ? -1 : 1;
                int c = string.Compare(a, b, StringComparison.CurrentCulture);
                return c != 0 ? c : string.CompareOrdinal(a, b);
            });
            return list;
        }
    }
}

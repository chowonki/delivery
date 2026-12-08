// .xlsx 읽기 (시트별 행 목록). 외부 라이브러리 없이 OpenXML을 직접 읽어요.
using System;
using System.Collections.Generic;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Text;
using System.Xml;

namespace DeliveryCheck
{
    sealed class Sheet
    {
        public string Name;
        public readonly List<string[]> Rows = new List<string[]>();   // Rows[i]는 엑셀 i+1행. 빈 칸은 null
        public Sheet(string name) { Name = name; }
    }

    static class XlsxReader
    {
        static XmlReaderSettings Settings => new XmlReaderSettings { DtdProcessing = DtdProcessing.Prohibit, XmlResolver = null };

        static ZipArchiveEntry Find(ZipArchive zip, string path)
        {
            path = path.TrimStart('/').Replace('\\', '/');
            return zip.Entries.FirstOrDefault(e => string.Equals(e.FullName, path, StringComparison.OrdinalIgnoreCase));
        }

        // "xl/worksheets/../x.xml" 같은 상대 경로 정리
        static string Resolve(string baseDir, string target)
        {
            if (target.StartsWith("/")) return target.Substring(1);
            var parts = baseDir.Split(new[] { '/' }, StringSplitOptions.RemoveEmptyEntries).ToList();
            foreach (string p in target.Split('/'))
            {
                if (p == "..") { if (parts.Count > 0) parts.RemoveAt(parts.Count - 1); }
                else if (p.Length > 0 && p != ".") parts.Add(p);
            }
            return string.Join("/", parts);
        }

        static bool IsText(XmlReader r) =>
            r.NodeType == XmlNodeType.Text || r.NodeType == XmlNodeType.CDATA || r.NodeType == XmlNodeType.Whitespace || r.NodeType == XmlNodeType.SignificantWhitespace;

        // 현재 요소(<si> 또는 <is>) 안의 <t>만 모아요 (윗주 rPh는 빼요). 끝나면 그 요소의 끝 태그에 있어요.
        static string ReadRichText(XmlReader r)
        {
            if (r.IsEmptyElement) return "";
            var sb = new StringBuilder();
            int depth = r.Depth, rph = -1;
            bool inT = false;
            while (r.Read())
            {
                if (r.NodeType == XmlNodeType.EndElement)
                {
                    if (r.Depth == depth) break;
                    if (r.LocalName == "t") inT = false;
                    else if (r.Depth == rph) rph = -1;
                }
                else if (r.NodeType == XmlNodeType.Element)
                {
                    if (r.IsEmptyElement) continue;
                    if (r.LocalName == "rPh" && rph < 0) rph = r.Depth;
                    else if (r.LocalName == "t" && rph < 0) inT = true;
                }
                else if (inT && IsText(r)) sb.Append(r.Value);
            }
            return sb.ToString();
        }

        static List<string> SharedStrings(ZipArchive zip, string path)
        {
            var list = new List<string>();
            var e = path == null ? null : Find(zip, path);
            if (e == null) return list;
            using (var s = e.Open())
            using (var r = XmlReader.Create(s, Settings))
                while (r.Read())
                    if (r.NodeType == XmlNodeType.Element && r.LocalName == "si") list.Add(ReadRichText(r));
            return list;
        }

        static int ColumnOf(string cellRef)
        {
            int c = 0;
            foreach (char ch in cellRef)
            {
                if (ch >= 'A' && ch <= 'Z') c = c * 26 + (ch - 'A' + 1);
                else if (ch >= 'a' && ch <= 'z') c = c * 26 + (ch - 'a' + 1);
                else break;
            }
            return c - 1;
        }

        static Sheet ReadSheet(ZipArchiveEntry entry, string name, List<string> shared, int maxRows)
        {
            var sheet = new Sheet(name);
            using (var s = entry.Open())
            using (var r = XmlReader.Create(s, Settings))
            {
                List<string> cur = null;
                int rowNo = 0, col = -1;
                while (r.Read())
                {
                    if (r.NodeType == XmlNodeType.Element && r.LocalName == "row")
                    {
                        rowNo = int.TryParse(r.GetAttribute("r"), out int n) ? n : rowNo + 1;
                        if (rowNo > maxRows) throw new InvalidDataException("한 시트는 100,000행까지 지원해요.");
                        while (sheet.Rows.Count < rowNo - 1) sheet.Rows.Add(new string[0]);
                        cur = new List<string>();
                        col = -1;
                        if (r.IsEmptyElement) { sheet.Rows.Add(cur.ToArray()); cur = null; }
                    }
                    else if (r.NodeType == XmlNodeType.EndElement && r.LocalName == "row")
                    {
                        if (cur != null) sheet.Rows.Add(cur.ToArray());
                        cur = null;
                    }
                    else if (r.NodeType == XmlNodeType.Element && r.LocalName == "c" && cur != null)
                    {
                        string cellRef = r.GetAttribute("r");
                        col = cellRef != null ? ColumnOf(cellRef) : col + 1;
                        if (col < 0 || col > 16383) continue;
                        string type = r.GetAttribute("t");
                        string value = null;
                        if (!r.IsEmptyElement)
                        {
                            int depth = r.Depth;
                            bool inV = false;
                            StringBuilder vb = null;
                            while (r.Read())
                            {
                                if (r.NodeType == XmlNodeType.EndElement)
                                {
                                    if (r.Depth == depth) break;
                                    if (r.LocalName == "v") inV = false;
                                }
                                else if (r.NodeType == XmlNodeType.Element)
                                {
                                    if (r.LocalName == "v") { vb = vb ?? new StringBuilder(); inV = !r.IsEmptyElement; }
                                    else if (r.LocalName == "is") value = ReadRichText(r);
                                }
                                else if (inV && IsText(r)) vb.Append(r.Value);
                            }
                            if (value == null && vb != null) value = vb.ToString();
                        }
                        if (value != null)
                        {
                            if (type == "s") value = int.TryParse(value, out int i) && i >= 0 && i < shared.Count ? shared[i] : "";
                            else if (type == "b") value = value == "1" ? "TRUE" : "FALSE";
                        }
                        while (cur.Count <= col) cur.Add(null);
                        cur[col] = value;
                    }
                }
            }
            return sheet;
        }

        public static List<Sheet> Read(byte[] bytes, int maxRows)
        {
            var sheets = new List<Sheet>();
            ZipArchive zip;
            try { zip = new ZipArchive(new MemoryStream(bytes, false), ZipArchiveMode.Read); }
            catch (InvalidDataException) { throw new InvalidDataException(".xlsx 파일을 읽지 못했어요. 엑셀에서 열리는지 확인해 주세요."); }
            using (zip)
            {
                var wb = Find(zip, "xl/workbook.xml") ?? throw new InvalidDataException(".xlsx 통합 문서가 아니에요.");

                // 관계: rId → 경로, sharedStrings 위치
                var rels = new Dictionary<string, string>();
                string sharedPath = "xl/sharedStrings.xml";
                var relEntry = Find(zip, "xl/_rels/workbook.xml.rels");
                if (relEntry != null)
                    using (var s = relEntry.Open())
                    using (var r = XmlReader.Create(s, Settings))
                        while (r.Read())
                        {
                            if (r.NodeType != XmlNodeType.Element || r.LocalName != "Relationship") continue;
                            string id = r.GetAttribute("Id"), target = r.GetAttribute("Target"), type = r.GetAttribute("Type");
                            if (id == null || target == null) continue;
                            string full = Resolve("xl", target);
                            rels[id] = full;
                            if (type != null && type.EndsWith("/sharedStrings")) sharedPath = full;
                        }
                var shared = SharedStrings(zip, sharedPath);

                var order = new List<(string Name, string Path)>();
                using (var s = wb.Open())
                using (var r = XmlReader.Create(s, Settings))
                    while (r.Read())
                    {
                        if (r.NodeType != XmlNodeType.Element || r.LocalName != "sheet") continue;
                        string id = r.GetAttribute("id", "http://schemas.openxmlformats.org/officeDocument/2006/relationships") ?? r.GetAttribute("r:id");
                        if (id != null && rels.TryGetValue(id, out string path)) order.Add((r.GetAttribute("name"), path));
                    }

                foreach (var (name, path) in order)
                {
                    var e = Find(zip, path);
                    if (e != null && path.Contains("worksheets/")) sheets.Add(ReadSheet(e, name, shared, maxRows));
                }
            }
            return sheets;
        }
    }
}

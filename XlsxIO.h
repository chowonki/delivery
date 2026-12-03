#pragma once
// .xlsx 읽기(시트별 행 목록)와 결과 저장용 쓰기

namespace Delivery {

using namespace System;
using namespace System::Collections::Generic;
using namespace System::IO;
using namespace System::IO::Compression;
using namespace System::Security;
using namespace System::Text;
using namespace System::Text::RegularExpressions;
using namespace System::Xml;

public ref class Sheet {
public:
    String^ Name;
    List<array<String^>^>^ Rows;   // Rows[i]는 엑셀 i+1행. 빈 칸은 nullptr
    Sheet(String^ name) : Name(name), Rows(gcnew List<array<String^>^>()) {}
};

ref class XlsxReader abstract sealed {
    static XmlReaderSettings^ Settings() {
        XmlReaderSettings^ s = gcnew XmlReaderSettings();
        s->DtdProcessing = DtdProcessing::Prohibit;
        s->XmlResolver = nullptr;
        s->IgnoreWhitespace = false;
        return s;
    }

    static ZipArchiveEntry^ Find(ZipArchive^ zip, String^ path) {
        path = path->TrimStart(L'/')->Replace(L'\\', L'/');
        for each (ZipArchiveEntry^ e in zip->Entries)
            if (String::Equals(e->FullName, path, StringComparison::OrdinalIgnoreCase)) return e;
        return nullptr;
    }

    // "xl/worksheets/../x.xml" 같은 상대 경로 정리
    static String^ Resolve(String^ baseDir, String^ target) {
        if (target->StartsWith(L"/")) return target->Substring(1);
        List<String^>^ parts = gcnew List<String^>(baseDir->Split(gcnew array<wchar_t>{ L'/' }, StringSplitOptions::RemoveEmptyEntries));
        for each (String^ p in target->Split(L'/')) {
            if (String::Equals(p, L"..")) { if (parts->Count) parts->RemoveAt(parts->Count - 1); }
            else if (p->Length && !String::Equals(p, L".")) parts->Add(p);
        }
        return String::Join(L"/", parts);
    }

    static bool IsText(XmlReader^ r) {
        XmlNodeType t = r->NodeType;
        return t == XmlNodeType::Text || t == XmlNodeType::CDATA || t == XmlNodeType::Whitespace || t == XmlNodeType::SignificantWhitespace;
    }

    // 현재 요소(<si> 또는 <is>) 안의 <t>만 모아요 (윗주 rPh는 빼요). 끝나면 그 요소의 끝 태그에 있어요.
    static String^ ReadRichText(XmlReader^ r) {
        StringBuilder^ sb = gcnew StringBuilder();
        if (r->IsEmptyElement) return L"";
        int depth = r->Depth, rph = -1;
        bool inT = false;
        while (r->Read()) {
            if (r->NodeType == XmlNodeType::EndElement) {
                if (r->Depth == depth) break;
                if (String::Equals(r->LocalName, L"t")) inT = false;
                else if (r->Depth == rph) rph = -1;
            } else if (r->NodeType == XmlNodeType::Element) {
                if (r->IsEmptyElement) continue;
                if (String::Equals(r->LocalName, L"rPh") && rph < 0) rph = r->Depth;
                else if (String::Equals(r->LocalName, L"t") && rph < 0) inT = true;
            } else if (inT && IsText(r)) {
                sb->Append(r->Value);
            }
        }
        return sb->ToString();
    }

    static List<String^>^ SharedStrings(ZipArchive^ zip, String^ path) {
        List<String^>^ list = gcnew List<String^>();
        ZipArchiveEntry^ e = path == nullptr ? nullptr : Find(zip, path);
        if (e == nullptr) return list;
        Stream^ s = e->Open();
        XmlReader^ r = XmlReader::Create(s, Settings());
        try {
            while (r->Read())
                if (r->NodeType == XmlNodeType::Element && String::Equals(r->LocalName, L"si"))
                    list->Add(ReadRichText(r));
        } finally { delete r; delete s; }
        return list;
    }

    static int ColumnOf(String^ cellRef) {
        int c = 0;
        for each (wchar_t ch in cellRef) {
            if (ch >= L'A' && ch <= L'Z') c = c * 26 + (ch - L'A' + 1);
            else if (ch >= L'a' && ch <= L'z') c = c * 26 + (ch - L'a' + 1);
            else break;
        }
        return c - 1;
    }

    static Sheet^ ReadSheet(ZipArchiveEntry^ entry, String^ name, List<String^>^ shared, int maxRows) {
        Sheet^ sheet = gcnew Sheet(name);
        Stream^ s = entry->Open();
        XmlReader^ r = XmlReader::Create(s, Settings());
        try {
            List<String^>^ cur = nullptr;
            int rowNo = 0, col = -1;
            while (r->Read()) {
                if (r->NodeType == XmlNodeType::Element && String::Equals(r->LocalName, L"row")) {
                    String^ rn = r->GetAttribute(L"r");
                    int n;
                    rowNo = (rn != nullptr && Int32::TryParse(rn, n)) ? n : rowNo + 1;
                    if (rowNo > maxRows) throw gcnew InvalidDataException(L"한 시트는 100,000행까지 지원해요.");
                    while (sheet->Rows->Count < rowNo - 1) sheet->Rows->Add(gcnew array<String^>(0));
                    cur = gcnew List<String^>();
                    col = -1;
                    if (r->IsEmptyElement) { sheet->Rows->Add(cur->ToArray()); cur = nullptr; }
                } else if (r->NodeType == XmlNodeType::EndElement && String::Equals(r->LocalName, L"row")) {
                    if (cur != nullptr) sheet->Rows->Add(cur->ToArray());
                    cur = nullptr;
                } else if (r->NodeType == XmlNodeType::Element && String::Equals(r->LocalName, L"c") && cur != nullptr) {
                    String^ cellRef = r->GetAttribute(L"r");
                    col = cellRef != nullptr ? ColumnOf(cellRef) : col + 1;
                    if (col < 0 || col > 16383) continue;
                    String^ type = r->GetAttribute(L"t");
                    String^ value = nullptr;
                    if (!r->IsEmptyElement) {
                        int depth = r->Depth;
                        bool inV = false;
                        StringBuilder^ vb = nullptr;
                        while (r->Read()) {
                            if (r->NodeType == XmlNodeType::EndElement) {
                                if (r->Depth == depth) break;
                                if (String::Equals(r->LocalName, L"v")) inV = false;
                            } else if (r->NodeType == XmlNodeType::Element) {
                                if (String::Equals(r->LocalName, L"v")) {
                                    if (vb == nullptr) vb = gcnew StringBuilder();
                                    inV = !r->IsEmptyElement;
                                } else if (String::Equals(r->LocalName, L"is")) {
                                    value = ReadRichText(r);
                                }
                            } else if (inV && IsText(r)) {
                                vb->Append(r->Value);
                            }
                        }
                        if (value == nullptr && vb != nullptr) value = vb->ToString();
                    }
                    if (value != nullptr) {
                        if (String::Equals(type, L"s")) {
                            int i;
                            value = Int32::TryParse(value, i) && i >= 0 && i < shared->Count ? shared[i] : L"";
                        } else if (String::Equals(type, L"b")) {
                            value = String::Equals(value, L"1") ? L"TRUE" : L"FALSE";
                        }
                    }
                    while (cur->Count <= col) cur->Add(nullptr);
                    cur[col] = value;
                }
            }
        } finally { delete r; delete s; }
        return sheet;
    }

public:
    static List<Sheet^>^ Read(array<Byte>^ bytes, int maxRows) {
        List<Sheet^>^ sheets = gcnew List<Sheet^>();
        MemoryStream^ ms = gcnew MemoryStream(bytes, false);
        ZipArchive^ zip;
        try { zip = gcnew ZipArchive(ms, ZipArchiveMode::Read); }
        catch (InvalidDataException^) { throw gcnew InvalidDataException(L".xlsx 파일을 읽지 못했어요. 엑셀에서 열리는지 확인해 주세요."); }
        try {
            ZipArchiveEntry^ wb = Find(zip, L"xl/workbook.xml");
            if (wb == nullptr) throw gcnew InvalidDataException(L".xlsx 통합 문서가 아니에요.");

            // 관계: rId → 경로, sharedStrings 위치
            Dictionary<String^, String^>^ rels = gcnew Dictionary<String^, String^>();
            String^ sharedPath = L"xl/sharedStrings.xml";
            ZipArchiveEntry^ relEntry = Find(zip, L"xl/_rels/workbook.xml.rels");
            if (relEntry != nullptr) {
                Stream^ s = relEntry->Open();
                XmlReader^ r = XmlReader::Create(s, Settings());
                try {
                    while (r->Read()) {
                        if (r->NodeType != XmlNodeType::Element || !String::Equals(r->LocalName, L"Relationship")) continue;
                        String^ id = r->GetAttribute(L"Id");
                        String^ target = r->GetAttribute(L"Target");
                        String^ type = r->GetAttribute(L"Type");
                        if (id == nullptr || target == nullptr) continue;
                        String^ full = Resolve(L"xl", target);
                        rels[id] = full;
                        if (type != nullptr && type->EndsWith(L"/sharedStrings")) sharedPath = full;
                    }
                } finally { delete r; delete s; }
            }
            List<String^>^ shared = SharedStrings(zip, sharedPath);

            Stream^ s = wb->Open();
            XmlReader^ r = XmlReader::Create(s, Settings());
            List<KeyValuePair<String^, String^>>^ order = gcnew List<KeyValuePair<String^, String^>>();
            try {
                while (r->Read()) {
                    if (r->NodeType != XmlNodeType::Element || !String::Equals(r->LocalName, L"sheet")) continue;
                    String^ name = r->GetAttribute(L"name");
                    String^ id = r->GetAttribute(L"id", L"http://schemas.openxmlformats.org/officeDocument/2006/relationships");
                    if (id == nullptr) id = r->GetAttribute(L"r:id");
                    String^ path;
                    if (id != nullptr && rels->TryGetValue(id, path)) order->Add(KeyValuePair<String^, String^>(name, path));
                }
            } finally { delete r; delete s; }

            for each (KeyValuePair<String^, String^> kv in order) {
                ZipArchiveEntry^ e = Find(zip, kv.Value);
                if (e != nullptr && kv.Value->Contains(L"worksheets/")) sheets->Add(ReadSheet(e, kv.Key, shared, maxRows));
            }
        } finally { delete zip; }
        return sheets;
    }
};

// 결과 저장. 숫자 칸(Double^)은 숫자로, 나머지는 글자로 적어요.
ref class XlsxWriter abstract sealed {
    static void Put(ZipArchive^ zip, String^ name, String^ content) {
        ZipArchiveEntry^ e = zip->CreateEntry(name, CompressionLevel::Optimal);
        StreamWriter^ w = gcnew StreamWriter(e->Open(), gcnew UTF8Encoding(false));
        try { w->Write(content); } finally { delete w; }
    }
    static String^ Col(int j) {
        String^ s = L"";
        for (int n = j + 1; n > 0; n = (n - 1) / 26) s = Char::ConvertFromUtf32(L'A' + (n - 1) % 26) + s;
        return s;
    }
    static String^ Safe(String^ s) {
        s = Regex::Replace(s == nullptr ? L"" : s, L"[\\t\\r\\n]+", L" ");
        s = Regex::Replace(s, L"[\\u0000-\\u001F\\u007F\\uFFFE\\uFFFF]", L"");
        return SecurityElement::Escape(s);
    }
public:
    static void Write(String^ path, String^ sheetName, List<array<Object^>^>^ rows, array<int>^ widths) {
        StringBuilder^ sb = gcnew StringBuilder();
        for (int i = 0; i < rows->Count; ++i) {
            sb->AppendFormat(L"<row r=\"{0}\">", i + 1);
            array<Object^>^ row = rows[i];
            for (int j = 0; j < row->Length; ++j) {
                Object^ v = row[j];
                int rowNo = i + 1;
                String^ addr = Col(j) + rowNo.ToString();
                if (v == nullptr) continue;
                Double^ d = dynamic_cast<Double^>(v);
                if (d != nullptr)
                    sb->AppendFormat(L"<c r=\"{0}\"{2}><v>{1}</v></c>", addr, d->ToString(Globalization::CultureInfo::InvariantCulture), i == 0 ? L" s=\"1\"" : L"");
                else
                    sb->AppendFormat(L"<c r=\"{0}\" t=\"inlineStr\"{2}><is><t xml:space=\"preserve\">{1}</t></is></c>", addr, Safe(v->ToString()), i == 0 ? L" s=\"1\"" : L"");
            }
            sb->Append(L"</row>");
        }
        StringBuilder^ cols = gcnew StringBuilder();
        if (widths != nullptr && widths->Length) {
            cols->Append(L"<cols>");
            for (int j = 0; j < widths->Length; ++j)
                cols->AppendFormat(L"<col min=\"{0}\" max=\"{0}\" width=\"{1}\" customWidth=\"1\"/>", j + 1, widths[j]);
            cols->Append(L"</cols>");
        }
        String^ head = L"<?xml version=\"1.0\" encoding=\"UTF-8\" standalone=\"yes\"?>";
        String^ sheet = head + L"<worksheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
            L"<sheetViews><sheetView workbookViewId=\"0\"><pane ySplit=\"1\" topLeftCell=\"A2\" activePane=\"bottomLeft\" state=\"frozen\"/></sheetView></sheetViews>"
            + cols->ToString() + L"<sheetData>" + sb->ToString() + L"</sheetData></worksheet>";
        String^ styles = head + L"<styleSheet xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\">"
            L"<fonts count=\"2\"><font><sz val=\"11\"/><name val=\"맑은 고딕\"/></font><font><b/><sz val=\"11\"/><name val=\"맑은 고딕\"/></font></fonts>"
            L"<fills count=\"2\"><fill><patternFill patternType=\"none\"/></fill><fill><patternFill patternType=\"gray125\"/></fill></fills>"
            L"<borders count=\"1\"><border><left/><right/><top/><bottom/><diagonal/></border></borders>"
            L"<cellStyleXfs count=\"1\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\"/></cellStyleXfs>"
            L"<cellXfs count=\"2\"><xf numFmtId=\"0\" fontId=\"0\" fillId=\"0\" borderId=\"0\" xfId=\"0\"/>"
            L"<xf numFmtId=\"0\" fontId=\"1\" fillId=\"0\" borderId=\"0\" xfId=\"0\" applyFont=\"1\"/></cellXfs></styleSheet>";

        String^ tmp = path + L".tmp";
        FileStream^ fs = gcnew FileStream(tmp, FileMode::Create, FileAccess::Write);
        ZipArchive^ zip = gcnew ZipArchive(fs, ZipArchiveMode::Create);
        try {
            Put(zip, L"[Content_Types].xml", head + L"<Types xmlns=\"http://schemas.openxmlformats.org/package/2006/content-types\">"
                L"<Default Extension=\"rels\" ContentType=\"application/vnd.openxmlformats-package.relationships+xml\"/>"
                L"<Default Extension=\"xml\" ContentType=\"application/xml\"/>"
                L"<Override PartName=\"/xl/workbook.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.sheet.main+xml\"/>"
                L"<Override PartName=\"/xl/worksheets/sheet1.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.worksheet+xml\"/>"
                L"<Override PartName=\"/xl/styles.xml\" ContentType=\"application/vnd.openxmlformats-officedocument.spreadsheetml.styles+xml\"/></Types>");
            Put(zip, L"_rels/.rels", head + L"<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                L"<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/officeDocument\" Target=\"xl/workbook.xml\"/></Relationships>");
            Put(zip, L"xl/workbook.xml", head + L"<workbook xmlns=\"http://schemas.openxmlformats.org/spreadsheetml/2006/main\" "
                L"xmlns:r=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships\">"
                L"<sheets><sheet name=\"" + SecurityElement::Escape(sheetName) + L"\" sheetId=\"1\" r:id=\"rId1\"/></sheets></workbook>");
            Put(zip, L"xl/_rels/workbook.xml.rels", head + L"<Relationships xmlns=\"http://schemas.openxmlformats.org/package/2006/relationships\">"
                L"<Relationship Id=\"rId1\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/worksheet\" Target=\"worksheets/sheet1.xml\"/>"
                L"<Relationship Id=\"rId2\" Type=\"http://schemas.openxmlformats.org/officeDocument/2006/relationships/styles\" Target=\"styles.xml\"/></Relationships>");
            Put(zip, L"xl/styles.xml", styles);
            Put(zip, L"xl/worksheets/sheet1.xml", sheet);
        } finally {
            delete zip;
        }
        if (File::Exists(path)) File::Delete(path);
        File::Move(tmp, path);
    }
};

} // namespace Delivery

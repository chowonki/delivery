#pragma once
// .xlsx 읽기 (시트별 행 목록)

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

} // namespace Delivery

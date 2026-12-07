#pragma once
// 탁송체크 화면

namespace Delivery {

using namespace System;
using namespace System::Collections::Generic;
using namespace System::Drawing;
using namespace System::Globalization;
using namespace System::IO;
using namespace System::Text;
using namespace System::Text::RegularExpressions;
using namespace System::Windows::Forms;

typedef System::Windows::Forms::DialogResult DlgResult;
typedef System::Windows::Forms::Padding Pad;

// ── 열기 암호 입력 ──
ref class PasswordDialog : Form {
    TextBox^ box;
public:
    PasswordDialog(String^ fileName, bool retry) {
        Text = L"엑셀 암호";
        Font = gcnew System::Drawing::Font(L"맑은 고딕", 9.75f);
        FormBorderStyle = System::Windows::Forms::FormBorderStyle::FixedDialog;
        MaximizeBox = false; MinimizeBox = false; ShowInTaskbar = false; ShowIcon = false;
        StartPosition = FormStartPosition::CenterParent;
        AutoScaleMode = System::Windows::Forms::AutoScaleMode::Dpi;
        ClientSize = System::Drawing::Size(420, 150);

        Label^ l = gcnew Label();
        l->Text = (retry ? L"암호가 맞지 않아요. 다시 입력해 주세요.\r\n" : L"") + fileName + L"\r\n열기 암호를 입력해 주세요. (저장하지 않아요)";
        l->Location = Point(14, 12); l->Size = System::Drawing::Size(392, 54);
        l->ForeColor = retry ? Color::Firebrick : SystemColors::ControlText;
        box = gcnew TextBox();
        box->UseSystemPasswordChar = true;
        box->Location = Point(14, 70); box->Width = 392;
        Button^ ok = gcnew Button(); ok->Text = L"열기"; ok->DialogResult = DlgResult::OK; ok->Location = Point(232, 108); ok->Width = 84;
        Button^ cancel = gcnew Button(); cancel->Text = L"건너뛰기"; cancel->DialogResult = DlgResult::Cancel; cancel->Location = Point(322, 108); cancel->Width = 84;
        AcceptButton = ok; CancelButton = cancel;
        Controls->Add(l); Controls->Add(box); Controls->Add(ok); Controls->Add(cancel);
    }
    property String^ Password { String^ get() { return box->Text; } }
};

// ── 중첩 일정·비용 고르기 ──
ref class ChoiceDialog : Form {
    ListBox^ list;
    List<Candidate^>^ items;
public:
    ChoiceDialog(String^ title, String^ plate, List<Candidate^>^ candidates, bool fee) {
        items = candidates;
        Text = title;
        Font = gcnew System::Drawing::Font(L"맑은 고딕", 9.75f);
        FormBorderStyle = System::Windows::Forms::FormBorderStyle::FixedDialog;
        MaximizeBox = false; MinimizeBox = false; ShowInTaskbar = false; ShowIcon = false;
        StartPosition = FormStartPosition::CenterParent;
        AutoScaleMode = System::Windows::Forms::AutoScaleMode::Dpi;
        ClientSize = System::Drawing::Size(640, 300);

        Label^ l = gcnew Label();
        l->Text = plate + L" — 맞는 기록을 골라 주세요. 일정을 고르면 같은 기록의 탁송비용·상태도 함께 바뀌어요.";
        l->Location = Point(12, 10); l->Size = System::Drawing::Size(616, 22);
        list = gcnew ListBox();
        list->Location = Point(12, 36); list->Size = System::Drawing::Size(616, 210);
        list->IntegralHeight = false;
        for each (Candidate^ c in candidates) {
            String^ value = fee ? c->Number.ToString(L"N0") + L"원" : c->Text;
            list->Items->Add(String::Format(L"{0}    ·  {1}  ·  {2}  ·  {3}", value, Rules::VendorName(c->Vendor), c->State, c->Source));
        }
        if (list->Items->Count) list->SelectedIndex = 0;
        list->DoubleClick += gcnew EventHandler(this, &ChoiceDialog::OnPick);
        Button^ ok = gcnew Button(); ok->Text = L"고르기"; ok->DialogResult = DlgResult::OK; ok->Location = Point(452, 258); ok->Width = 84;
        Button^ cancel = gcnew Button(); cancel->Text = L"취소"; cancel->DialogResult = DlgResult::Cancel; cancel->Location = Point(544, 258); cancel->Width = 84;
        AcceptButton = ok; CancelButton = cancel;
        Controls->Add(l); Controls->Add(list); Controls->Add(ok); Controls->Add(cancel);
    }
    property int ChosenId {
        int get() { return list->SelectedIndex >= 0 ? items[list->SelectedIndex]->Id : -1; }
    }
private:
    void OnPick(Object^, EventArgs^) { if (list->SelectedIndex >= 0) { DialogResult = DlgResult::OK; Close(); } }
};

// ── 메인 화면 ──
public ref class MainForm : public Form {
    literal int C_PICK = 0;
    literal int C_DONE = 1;
    literal int C_SCHEDULE = 2;
    literal int C_PLATE = 3;
    literal int C_AMOUNT = 4;
    literal int C_FEE = 5;
    literal int C_VAT = 6;
    literal int C_MEANING = 7;
    literal int C_STATUS = 8;
    literal int C_DATE = 9;
    literal int C_VENDOR = 10;
    literal int C_CARRIER = 11;
    literal int C_ORIGIN = 12;
    literal int C_NOTES = 13;
    literal int C_SOURCE = 14;
    literal int MAX_FILE_BYTES = 40 * 1024 * 1024;

    RichTextBox^ vehiclesBox;
    Label^ vehiclesInfo;
    ListView^ fileList;
    DataGridView^ grid;
    FlowLayoutPanel^ filterBar;
    List<RadioButton^>^ filterButtons;
    TextBox^ searchBox;
    RichTextBox^ slackBox;
    ToolStripStatusLabel^ status;

    List<VendorFile^>^ files;
    List<Result^>^ results;
    ParsedInput^ parsed;
    String^ filter;
    bool rendering;
    DataGridViewCell^ checkDragStart;
    int checkDragRow;
    bool checkDragValue, checkDragging;
    Button^ undoButton;
    Dictionary<DataGridViewCell^, bool>^ oldChecks = gcnew Dictionary<DataGridViewCell^, bool>();
    Dictionary<Result^, Result^>^ oldReplies = gcnew Dictionary<Result^, Result^>();
    bool recordingChecks;

    static array<String^>^ FilterKeys;
    static array<String^>^ FilterNames;
    static MainForm() {
        FilterKeys = gcnew array<String^>{ L"all", L"confirmed", L"progress", L"jeju", L"carrier", L"slack", L"slack-replies", L"review" };
        FilterNames = gcnew array<String^>{ L"전체", L"금액 확인", L"진행 중", L"제주 출발", L"캐리어탁송", L"렌톡 문의 (캐리어·제주 제외)", L"슬랙 답변", L"확인 필요" };
    }

public:
    MainForm() {
        files = gcnew List<VendorFile^>();
        results = nullptr;
        filter = L"all";
        filterButtons = gcnew List<RadioButton^>();
        Text = L"탁송체크";
        try { this->Icon = System::Drawing::Icon::ExtractAssociatedIcon(Application::ExecutablePath); } catch (Exception^) {}
        Font = gcnew System::Drawing::Font(L"맑은 고딕", 9.75f);
        AutoScaleMode = System::Windows::Forms::AutoScaleMode::Dpi;
        ClientSize = System::Drawing::Size(1280, 800);
        MinimumSize = System::Drawing::Size(980, 620);
        StartPosition = FormStartPosition::CenterScreen;
        AllowDrop = true;
        DragEnter += gcnew DragEventHandler(this, &MainForm::OnDragEnter);
        DragDrop += gcnew DragEventHandler(this, &MainForm::OnDragDrop);
        BuildUi();
        UpdateVehicleInfo();
        RenderFilters();
        SetStatus(L"차량목록을 붙여넣고 업체 파일을 첨부한 뒤 [차량 조회]를 눌러요.");
    }

private:
    // ───────────── 화면 구성 ─────────────
    Button^ MakeButton(String^ text, EventHandler^ click) {
        Button^ b = gcnew Button();
        b->Text = text; b->AutoSize = true;
        b->Padding = Pad(6, 2, 6, 2);
        b->Margin = Pad(0, 0, 6, 6);
        b->Click += click;
        return b;
    }

    GroupBox^ Group(String^ title) {
        GroupBox^ g = gcnew GroupBox();
        g->Text = title; g->Dock = DockStyle::Fill;
        g->Padding = Pad(8, 6, 8, 8);
        g->Margin = Pad(0, 0, 8, 0);
        return g;
    }

    void BuildUi() {
        // ① ② ③ 입력 영역
        TableLayoutPanel^ top = gcnew TableLayoutPanel();
        top->Dock = DockStyle::Top; top->Height = 230;
        top->Padding = Pad(10, 8, 10, 4);
        top->ColumnCount = 3; top->RowCount = 1;
        top->ColumnStyles->Add(gcnew ColumnStyle(SizeType::Percent, 32));
        top->ColumnStyles->Add(gcnew ColumnStyle(SizeType::Percent, 52));
        top->ColumnStyles->Add(gcnew ColumnStyle(SizeType::Percent, 16));

        GroupBox^ g1 = Group(L"① 차량목록 — 한 줄에 한 대 (날짜·시간 붙은 줄도 돼요)");
        vehiclesBox = gcnew RichTextBox();
        vehiclesBox->ScrollBars = RichTextBoxScrollBars::Vertical;
        vehiclesBox->DetectUrls = false;
        vehiclesBox->MaxLength = 32767;
        vehiclesBox->Dock = DockStyle::Fill;
        vehiclesBox->TextChanged += gcnew EventHandler(this, &MainForm::OnInputChanged);
        vehiclesInfo = gcnew Label();
        vehiclesInfo->Dock = DockStyle::Bottom; vehiclesInfo->Height = 22;
        vehiclesInfo->TextAlign = ContentAlignment::MiddleLeft;
        g1->Controls->Add(vehiclesBox); g1->Controls->Add(vehiclesInfo);

        GroupBox^ g2 = Group(L"② 업체 파일 — 한빛탁송·오픈마일·렌톡 .xlsx (끌어다 놓아도 돼요)");
        fileList = gcnew ListView();
        fileList->View = View::Details; fileList->FullRowSelect = true; fileList->GridLines = true;
        fileList->HideSelection = false; fileList->Dock = DockStyle::Fill; fileList->AllowDrop = true;
        fileList->Columns->Add(L"파일", 230); fileList->Columns->Add(L"업체", 110);
        fileList->Columns->Add(L"시트", 110); fileList->Columns->Add(L"기록", 60, HorizontalAlignment::Right);
        fileList->Columns->Add(L"확인할 점", 260);
        fileList->DragEnter += gcnew DragEventHandler(this, &MainForm::OnDragEnter);
        fileList->DragDrop += gcnew DragEventHandler(this, &MainForm::OnDragDrop);
        fileList->KeyDown += gcnew KeyEventHandler(this, &MainForm::OnFileKey);
        FlowLayoutPanel^ fileButtons = gcnew FlowLayoutPanel();
        fileButtons->Dock = DockStyle::Bottom; fileButtons->Height = 38;
        fileButtons->Padding = Pad(0, 6, 0, 0);
        fileButtons->Controls->Add(MakeButton(L"파일 추가…", gcnew EventHandler(this, &MainForm::OnAddFiles)));
        fileButtons->Controls->Add(MakeButton(L"선택 빼기", gcnew EventHandler(this, &MainForm::OnRemoveFiles)));
        g2->Controls->Add(fileList); g2->Controls->Add(fileButtons);

        FlowLayoutPanel^ actions = gcnew FlowLayoutPanel();
        actions->Dock = DockStyle::Fill; actions->FlowDirection = FlowDirection::TopDown;
        actions->Padding = Pad(0, 14, 0, 0);
        Button^ run = MakeButton(L"③ 차량 조회", gcnew EventHandler(this, &MainForm::OnRun));
        run->Font = gcnew System::Drawing::Font(Font->FontFamily, 12.0f, FontStyle::Bold);
        run->AutoSize = false; run->Size = System::Drawing::Size(170, 56);
        actions->Controls->Add(run);
        Button^ reset = MakeButton(L"전체 초기화", gcnew EventHandler(this, &MainForm::OnReset));
        reset->AutoSize = false; reset->Size = System::Drawing::Size(170, 34);
        actions->Controls->Add(reset);
        undoButton = MakeButton(L"작업 되돌리기", gcnew EventHandler(this, &MainForm::OnUndo));
        undoButton->Enabled = false;
        actions->Controls->Add(undoButton);

        top->Controls->Add(g1, 0, 0); top->Controls->Add(g2, 1, 0); top->Controls->Add(actions, 2, 0);

        // 걸러 보기
        filterBar = gcnew FlowLayoutPanel();
        filterBar->Dock = DockStyle::Top; filterBar->AutoSize = true;
        filterBar->Padding = Pad(10, 6, 10, 0);
        for (int i = 0; i < FilterKeys->Length; ++i) {
            RadioButton^ rb = gcnew RadioButton();
            rb->Appearance = Appearance::Button; rb->AutoSize = true;
            rb->Tag = FilterKeys[i]; rb->Text = FilterNames[i];
            rb->Margin = Pad(0, 0, 4, 6);
            rb->Padding = Pad(4, 1, 4, 1);
            rb->Checked = i == 0;
            rb->CheckedChanged += gcnew EventHandler(this, &MainForm::OnFilter);
            filterButtons->Add(rb);
            filterBar->Controls->Add(rb);
        }
        Label^ sl = gcnew Label(); sl->Text = L"차량번호 검색"; sl->AutoSize = true; sl->Margin = Pad(16, 6, 4, 0);
        searchBox = gcnew TextBox(); searchBox->Width = 140; searchBox->Margin = Pad(0, 2, 0, 0);
        searchBox->TextChanged += gcnew EventHandler(this, &MainForm::OnSearch);
        filterBar->Controls->Add(sl); filterBar->Controls->Add(searchBox);

        // 결과 표
        grid = gcnew DataGridView();
        grid->Dock = DockStyle::Fill;
        grid->AllowUserToAddRows = false; grid->AllowUserToDeleteRows = false; grid->AllowUserToResizeRows = false;
        grid->RowHeadersVisible = false;
        grid->SelectionMode = DataGridViewSelectionMode::CellSelect;
        grid->BackgroundColor = SystemColors::Window;
        grid->AutoSizeColumnsMode = DataGridViewAutoSizeColumnsMode::None;
        grid->ClipboardCopyMode = DataGridViewClipboardCopyMode::EnableWithoutHeaderText;
        grid->EditMode = DataGridViewEditMode::EditOnEnter;
        AddCheck(L"선택", 44); AddCheck(L"완료", 44);
        array<String^>^ heads = Rules::Headers();
        array<int>^ widths = gcnew array<int>{ 130, 92, 120, 96, 80, 140, 150, 120, 80, 90, 200, 220, 220 };
        for (int i = 0; i < heads->Length; ++i) {
            DataGridViewTextBoxColumn^ c = gcnew DataGridViewTextBoxColumn();
            c->HeaderText = heads[i]; c->Width = widths[i]; c->ReadOnly = true;
            c->SortMode = DataGridViewColumnSortMode::Automatic;
            if (i >= 2 && i <= 4) c->DefaultCellStyle->Alignment = DataGridViewContentAlignment::MiddleRight;
            grid->Columns->Add(c);
        }
        grid->CellDoubleClick += gcnew DataGridViewCellEventHandler(this, &MainForm::OnCellDoubleClick);
        grid->MouseDown += gcnew MouseEventHandler(this, &MainForm::OnCheckMouseDown);
        grid->MouseMove += gcnew MouseEventHandler(this, &MainForm::OnCheckMouseMove);
        grid->MouseUp += gcnew MouseEventHandler(this, &MainForm::OnCheckMouseUp);
        grid->CurrentCellDirtyStateChanged += gcnew EventHandler(this, &MainForm::OnDirty);
        grid->CellValueChanged += gcnew DataGridViewCellEventHandler(this, &MainForm::OnCheckChanged);
        grid->SortCompare += gcnew DataGridViewSortCompareEventHandler(this, &MainForm::OnSortCompare);
        grid->CellToolTipTextNeeded += gcnew DataGridViewCellToolTipTextNeededEventHandler(this, &MainForm::OnTip);

        // 아래: 슬랙 답변 · 복사
        TableLayoutPanel^ bottom = gcnew TableLayoutPanel();
        bottom->Dock = DockStyle::Bottom; bottom->Height = 150;
        bottom->Padding = Pad(10, 4, 10, 6);
        bottom->ColumnCount = 2;
        bottom->ColumnStyles->Add(gcnew ColumnStyle(SizeType::Percent, 70));
        bottom->ColumnStyles->Add(gcnew ColumnStyle(SizeType::Percent, 30));

        GroupBox^ g3 = Group(L"슬랙봇 답변 반영 — 한 줄에 '차량번호 - 금액' (여러 금액은 '1,000 / 2,000 = 3,000', X = 0원, 확인중 = 대기)");
        slackBox = gcnew RichTextBox();
        slackBox->ScrollBars = RichTextBoxScrollBars::Vertical;
        slackBox->DetectUrls = false;
        slackBox->MaxLength = 32767;
        slackBox->Dock = DockStyle::Fill;
        FlowLayoutPanel^ sb = gcnew FlowLayoutPanel();
        sb->Dock = DockStyle::Right; sb->Width = 110; sb->Padding = Pad(8, 0, 0, 0);
        sb->Controls->Add(MakeButton(L"답변 반영", gcnew EventHandler(this, &MainForm::OnSlack)));
        g3->Controls->Add(slackBox); g3->Controls->Add(sb);

        GroupBox^ g4 = Group(L"복사 — 체크한 줄이 있으면 체크한 줄만");
        FlowLayoutPanel^ out = gcnew FlowLayoutPanel();
        out->Dock = DockStyle::Fill;
        out->Controls->Add(MakeButton(L"차량번호 복사", gcnew EventHandler(this, &MainForm::OnCopyPlates)));
        g4->Controls->Add(out);

        bottom->Controls->Add(g3, 0, 0); bottom->Controls->Add(g4, 1, 0);

        StatusStrip^ strip = gcnew StatusStrip();
        status = gcnew ToolStripStatusLabel();
        status->Spring = true; status->TextAlign = ContentAlignment::MiddleLeft;
        strip->Items->Add(status);

        Controls->Add(grid);
        Controls->Add(filterBar);
        Controls->Add(top);
        Controls->Add(bottom);
        Controls->Add(strip);
    }

    void AddCheck(String^ title, int width) {
        DataGridViewCheckBoxColumn^ c = gcnew DataGridViewCheckBoxColumn();
        c->HeaderText = title; c->Width = width;
        c->SortMode = DataGridViewColumnSortMode::NotSortable;
        grid->Columns->Add(c);
    }

    void SetStatus(String^ text) { status->Text = text; }

    // ───────────── 입력 ─────────────
    void UpdateVehicleInfo() {
        parsed = Rules::ParseInput(vehiclesBox->Text);
        vehiclesInfo->Text = String::Format(L"차량 {0}대 · 형식 오류 {1}줄 · 입력 중복 {2}건",
                                            parsed->Vehicles->Count, parsed->Invalid->Count, parsed->Duplicates);
        vehiclesInfo->ForeColor = parsed->Invalid->Count ? Color::Firebrick : SystemColors::ControlText;
    }

    void ClearResults(String^ why) {
        if (results == nullptr) return;
        results = nullptr;
        ResetUndo();
        grid->Rows->Clear();
        RenderFilters();
        SetStatus(why);
    }

    void OnInputChanged(Object^, EventArgs^) {
        UpdateVehicleInfo();
        ClearResults(L"차량목록이 바뀌어서 결과를 지웠어요. 다시 조회해 주세요.");
    }

    void OnDragEnter(Object^, DragEventArgs^ e) {
        if (e->Data->GetDataPresent(DataFormats::FileDrop)) e->Effect = DragDropEffects::Copy;
    }

    void OnDragDrop(Object^, DragEventArgs^ e) {
        array<String^>^ paths = dynamic_cast<array<String^>^>(e->Data->GetData(DataFormats::FileDrop));
        if (paths != nullptr) AddFiles(paths);
    }

    void OnAddFiles(Object^, EventArgs^) {
        OpenFileDialog^ dlg = gcnew OpenFileDialog();
        dlg->Filter = L"엑셀 파일 (*.xlsx)|*.xlsx|모든 파일 (*.*)|*.*";
        dlg->Multiselect = true;
        dlg->Title = L"업체 파일 선택 (여러 개 가능)";
        if (dlg->ShowDialog(this) == DlgResult::OK) AddFiles(dlg->FileNames);
    }

    void OnFileKey(Object^ s, KeyEventArgs^ e) { if (e->KeyCode == Keys::Delete) OnRemoveFiles(s, e); }

    void OnRemoveFiles(Object^, EventArgs^) {
        if (!fileList->SelectedItems->Count) return;
        List<VendorFile^>^ remove = gcnew List<VendorFile^>();
        for each (ListViewItem^ it in fileList->SelectedItems) remove->Add(safe_cast<VendorFile^>(it->Tag));
        for each (VendorFile^ f in remove) files->Remove(f);
        RenderFiles();
        ClearResults(L"업체 파일이 바뀌어서 결과를 지웠어요. 다시 조회해 주세요.");
    }

    void AddFiles(array<String^>^ paths) {
        List<String^>^ errors = gcnew List<String^>();
        int added = 0;
        Cursor = Cursors::WaitCursor;
        try {
            for each (String^ path in paths) {
                String^ name = Path::GetFileName(path);
                bool dup = false;
                for each (VendorFile^ f in files) if (String::Equals(f->Path, path, StringComparison::OrdinalIgnoreCase)) dup = true;
                if (dup) { errors->Add(name + L": 이미 첨부했어요."); continue; }
                try {
                    VendorFile^ f = LoadVendor(path);
                    if (f == nullptr) continue;   // 암호 입력을 건너뜀
                    files->Add(f);
                    ++added;
                } catch (Exception^ ex) {
                    errors->Add(name + L": " + ex->Message);
                }
            }
        } finally {
            Cursor = Cursors::Default;
        }
        RenderFiles();
        if (added) ClearResults(L"업체 파일이 바뀌어서 결과를 지웠어요. 다시 조회해 주세요.");
        if (errors->Count)
            MessageBox::Show(this, L"읽지 못한 파일이 있어요.\r\n\r\n" + String::Join(L"\r\n", errors), Text, MessageBoxButtons::OK, MessageBoxIcon::Warning);
        else if (added)
            SetStatus(String::Format(L"업체 파일 {0}개를 첨부했어요.", added));
    }

    VendorFile^ LoadVendor(String^ path) {
        FileInfo^ info = gcnew FileInfo(path);
        if (!String::Equals(info->Extension, L".xlsx", StringComparison::OrdinalIgnoreCase))
            throw gcnew InvalidOperationException(L".xlsx 파일만 지원해요. 예전 .xls 파일이면 엑셀에서 .xlsx로 저장해 주세요.");
        if (info->Length > MAX_FILE_BYTES) throw gcnew InvalidOperationException(L"한 파일은 40MB까지 지원해요.");
        array<Byte>^ bytes = File::ReadAllBytes(path);
        if (OfficeCrypto::IsEncrypted(bytes)) {
            bool retry = false;
            while (true) {
                PasswordDialog^ dlg = gcnew PasswordDialog(info->Name, retry);
                Cursor = Cursors::Default;
                if (dlg->ShowDialog(this) != DlgResult::OK) return nullptr;
                Cursor = Cursors::WaitCursor;
                try { bytes = OfficeCrypto::Decrypt(bytes, dlg->Password); break; }
                catch (WrongPasswordException^) { retry = true; }
            }
        }
        VendorFile^ f = Rules::ReadSheets(XlsxReader::Read(bytes, 100100), info->Name);
        f->Path = path;
        return f;
    }

    void RenderFiles() {
        fileList->BeginUpdate();
        fileList->Items->Clear();
        for each (VendorFile^ f in files) {
            ListViewItem^ it = gcnew ListViewItem(f->Name);
            it->SubItems->Add(Rules::VendorsOf(f));
            it->SubItems->Add(String::Join(L", ", f->Sheets));
            int count = f->Records->Count;
            it->SubItems->Add(count.ToString(L"N0"));
            List<String^>^ notes = gcnew List<String^>(f->Warnings);
            if (f->Ignored) notes->Insert(0, String::Format(L"차량번호가 아닌 줄 {0}개는 건너뜀", f->Ignored));
            it->SubItems->Add(String::Join(L" / ", notes));
            if (f->Warnings->Count) it->ForeColor = Color::DarkOrange;
            it->ToolTipText = String::Join(L"\r\n", notes);
            it->Tag = f;
            fileList->Items->Add(it);
        }
        fileList->ShowItemToolTips = true;
        fileList->EndUpdate();
    }

    // ───────────── 조회 ─────────────
    void OnRun(Object^, EventArgs^) {
        UpdateVehicleInfo();
        if (!parsed->Vehicles->Count || !files->Count) {
            MessageBox::Show(this, L"차량목록과 업체 파일을 모두 넣어 주세요.", Text, MessageBoxButtons::OK, MessageBoxIcon::Information);
            return;
        }
        try {
            results = Rules::Lookup(parsed->Vehicles, files);
        } catch (Exception^ ex) {
            MessageBox::Show(this, L"조회 중 오류가 났어요.\r\n" + ex->Message, Text, MessageBoxButtons::OK, MessageBoxIcon::Error);
            return;
        }
        slackBox->Clear();
        RenderAll();
        SetStatus(String::Format(L"조회 완료 · 차량번호 {0}대 · 입력 중복 {1}건{2}", Rules::Unique(results)->Count, parsed->Duplicates,
                                 parsed->Invalid->Count ? String::Format(L" · 형식 오류로 뺀 줄 {0}개", parsed->Invalid->Count) : L""));
    }

    void OnReset(Object^, EventArgs^) {
        if (MessageBox::Show(this, L"차량목록, 첨부 파일, 결과를 모두 지울까요?", Text, MessageBoxButtons::YesNo, MessageBoxIcon::Question) != DlgResult::Yes)
            return;
        files->Clear();
        RenderFiles();
        results = nullptr;
        vehiclesBox->Clear();
        slackBox->Clear(); searchBox->Clear();
        ResetUndo();
        grid->Rows->Clear();
        RenderFilters();
        SetStatus(L"모두 지웠어요.");
    }

    // ───────────── 표시 ─────────────
    List<Result^>^ VisibleRows() {
        List<Result^>^ list = gcnew List<Result^>();
        if (results == nullptr) return list;
        String^ q = Regex::Replace(searchBox->Text, L"\\s", L"");
        for each (Result^ r in results)
            if (Rules::Includes(r, filter) && (!q->Length || r->Plate->Contains(q))) list->Add(r);
        return list;
    }

    void RenderFilters() {
        for each (RadioButton^ rb in filterButtons) {
            String^ key = safe_cast<String^>(rb->Tag);
            int i = Array::IndexOf(FilterKeys, key);
            if (results == nullptr) { rb->Text = FilterNames[i]; continue; }
            List<Result^>^ m = gcnew List<Result^>();
            for each (Result^ r in results) if (Rules::Includes(r, key)) m->Add(r);
            rb->Text = String::Format(L"{0} {1}", FilterNames[i], Rules::Unique(m)->Count);
        }
    }

    void RenderAll() {
        RenderFilters();
        RenderGrid();
    }

    static String^ Money(bool has, double v) { return has ? v.ToString(L"N0") : L""; }

    void FillRow(DataGridViewRow^ row, Result^ r) {
        String^ schedule = r->ScheduleConflict ? L"중첩 일정 · 선택 필요 ▾" : r->Schedule;
        String^ fee = r->ScheduleConflict ? L"일정 선택 후 표시" : r->FeeConflict ? L"탁송비용 중첩 · 선택 필요 ▾" : Money(r->HasFee, r->Fee);
        String^ vat = r->ScheduleConflict || r->FeeConflict ? L"" : Money(r->HasVat, r->Vat);
        String^ amount = r->SlackPending ? L"확인 중" : Money(r->HasAmount, r->Amount);
        array<Object^>^ v = gcnew array<Object^>{ nullptr, r->Done, schedule, r->Plate, amount, fee, vat, r->Meaning,
            Rules::StatusLabel(r), r->Date, r->Vendor, r->CarrierType, r->Origin, Rules::Notes(r), r->Sources };
        for (int i = 1; i < v->Length; ++i) row->Cells[i]->Value = v[i];
        row->Tag = r;
        PaintRow(row, r);
    }

    void PaintRow(DataGridViewRow^ row, Result^ r) {
        Color back = SystemColors::Window;
        if (Rules::Unresolved(r)) back = Color::FromArgb(255, 244, 204);
        if (r->Copied) back = Color::FromArgb(221, 235, 255);
        if (r->Done) back = Color::FromArgb(222, 245, 226);
        row->DefaultCellStyle->BackColor = back;
        Color fore = SystemColors::ControlText;
        if (String::Equals(r->Status, L"missing")) fore = Color::Firebrick;
        else if (String::Equals(r->Status, L"confirmed")) fore = Color::DarkGreen;
        else if (Rules::InProgress(r)) fore = Color::RoyalBlue;
        row->Cells[C_STATUS]->Style->ForeColor = fore;
        if (Rules::Unresolved(r)) {
            row->Cells[C_SCHEDULE]->Style->ForeColor = r->ScheduleConflict ? Color::DarkOrange : SystemColors::ControlText;
            row->Cells[C_FEE]->Style->ForeColor = r->FeeConflict ? Color::DarkOrange : SystemColors::GrayText;
        } else {
            row->Cells[C_SCHEDULE]->Style->ForeColor = SystemColors::ControlText;
            row->Cells[C_FEE]->Style->ForeColor = SystemColors::ControlText;
        }
    }

    void RenderGrid() {
        ResetUndo();
        rendering = true;
        try {
            grid->SuspendLayout();
            grid->Rows->Clear();
            for each (Result^ r in VisibleRows()) {
                int i = grid->Rows->Add();
                FillRow(grid->Rows[i], r);
                grid->Rows[i]->Cells[C_PICK]->Value = false;
            }
            grid->ResumeLayout();
        } finally { rendering = false; }
    }

    void RefreshRow(Result^ r) {
        rendering = true;
        try {
            for each (DataGridViewRow^ row in grid->Rows)
                if (row->Tag == r) FillRow(row, r);
        } finally { rendering = false; }
    }

    // 금액 칸은 숫자로 정렬해요 (빈칸·글자는 맨 앞).
    static double SortValue(Object^ v) {
        double n;
        String^ s = v == nullptr ? L"" : v->ToString()->Replace(L",", L"");
        return Double::TryParse(s, NumberStyles::Float, CultureInfo::InvariantCulture, n) ? n : -1e300;
    }
    void OnSortCompare(Object^, DataGridViewSortCompareEventArgs^ e) {
        if (e->Column->Index < C_AMOUNT || e->Column->Index > C_VAT) return;
        double a = SortValue(e->CellValue1), b = SortValue(e->CellValue2);
        e->SortResult = a < b ? -1 : a > b ? 1 : 0;
        e->Handled = true;
    }

    void OnFilter(Object^ sender, EventArgs^) {
        RadioButton^ rb = safe_cast<RadioButton^>(sender);
        if (!rb->Checked) return;
        filter = safe_cast<String^>(rb->Tag);
        RenderGrid();
    }

    void OnSearch(Object^, EventArgs^) { RenderGrid(); }

    void OnCheckMouseDown(Object^, MouseEventArgs^ e) {
        checkDragStart = nullptr;
        checkDragging = false;
        recordingChecks = false;
        if (e->Button != System::Windows::Forms::MouseButtons::Left) return;

        DataGridView::HitTestInfo^ hit = grid->HitTest(e->X, e->Y);
        if (hit->RowIndex < 0 || (hit->ColumnIndex != C_PICK && hit->ColumnIndex != C_DONE)) return;

        checkDragStart = grid->Rows[hit->RowIndex]->Cells[hit->ColumnIndex];
        checkDragRow = hit->RowIndex;
        Object^ value = checkDragStart->Value;
        checkDragValue = value == nullptr || !safe_cast<bool>(value);
    }

    void OnCheckMouseMove(Object^, MouseEventArgs^ e) {
        if (e->Button != System::Windows::Forms::MouseButtons::Left) {
            checkDragStart = nullptr;
            return;
        }
        if (checkDragStart == nullptr || checkDragStart->DataGridView != grid) return;

        DataGridView::HitTestInfo^ hit = grid->HitTest(e->X, e->Y);
        int column = checkDragStart->ColumnIndex;
        if (hit->RowIndex < 0 || hit->ColumnIndex != column || hit->RowIndex == checkDragRow) return;

        if (!checkDragging) {
            ResetUndo();
            recordingChecks = true;
        }
        checkDragging = true;
        int first = Math::Min(checkDragRow, hit->RowIndex);
        int last = Math::Max(checkDragRow, hit->RowIndex);
        for (int row = first; row <= last; ++row) {
            DataGridViewRow^ entry = grid->Rows[row];
            if (entry->Visible && !Object::Equals(entry->Cells[column]->Value, checkDragValue))
            {
                DataGridViewCell^ cell = entry->Cells[column];
                if (!oldChecks->ContainsKey(cell)) oldChecks->Add(cell, Convert::ToBoolean(cell->Value));
                cell->Value = checkDragValue;
                undoButton->Enabled = true;
            }
        }
        checkDragRow = hit->RowIndex;
    }

    void OnCheckMouseUp(Object^, MouseEventArgs^ e) {
        if (e->Button != System::Windows::Forms::MouseButtons::Left || checkDragStart == nullptr) return;
        recordingChecks = false;
        DataGridViewCell^ start = checkDragStart;
        checkDragStart = nullptr;
        if (!checkDragging || start->DataGridView != grid) return;

        // Releasing over the starting cell can also trigger the grid's normal click.
        DataGridView::HitTestInfo^ hit = grid->HitTest(e->X, e->Y);
        if (hit->RowIndex == start->RowIndex && hit->ColumnIndex == start->ColumnIndex)
            BeginInvoke(gcnew Action<DataGridViewCell^, bool>(this, &MainForm::FinishCheckDrag), start, checkDragValue);
    }

    void FinishCheckDrag(DataGridViewCell^ start, bool value) {
        if (start->DataGridView == grid && !Object::Equals(start->Value, value))
            start->Value = value;
    }

    void OnDirty(Object^, EventArgs^) {
        if (grid->IsCurrentCellDirty && grid->CurrentCell != nullptr && grid->CurrentCell->ColumnIndex <= C_DONE)
            grid->CommitEdit(DataGridViewDataErrorContexts::Commit);
    }

    void OnCheckChanged(Object^, DataGridViewCellEventArgs^ e) {
        if (rendering || e->RowIndex < 0 || e->ColumnIndex > C_DONE || e->ColumnIndex < 0) return;
        if (!recordingChecks && checkDragStart != nullptr && !checkDragging) ResetUndo();
        if (e->ColumnIndex != C_DONE) return;
        DataGridViewRow^ row = grid->Rows[e->RowIndex];
        Result^ r = safe_cast<Result^>(row->Tag);
        Object^ v = row->Cells[C_DONE]->Value;
        r->Done = v != nullptr && safe_cast<bool>(v);
        PaintRow(row, r);
    }

    void OnTip(Object^, DataGridViewCellToolTipTextNeededEventArgs^ e) {
        if (e->RowIndex < 0) return;
        Result^ r = dynamic_cast<Result^>(grid->Rows[e->RowIndex]->Tag);
        if (r == nullptr) return;
        if ((e->ColumnIndex == C_SCHEDULE && r->ScheduleConflict) || (e->ColumnIndex == C_FEE && r->FeeConflict))
            e->ToolTipText = L"두 번 눌러서 맞는 기록을 골라 주세요.";
        else if (e->ColumnIndex >= C_SCHEDULE)
            e->ToolTipText = (r->Sources->Length ? L"원본: " + r->Sources + L"\r\n" : L"") + L"두 번 누르면 값을 복사해요.";
    }

    // 두 번 누르기: 중첩 칸이면 고르기, 아니면 값 복사 (숫자는 쉼표 없이)
    void OnCellDoubleClick(Object^, DataGridViewCellEventArgs^ e) {
        if (e->RowIndex < 0 || e->ColumnIndex < C_SCHEDULE) return;
        DataGridViewRow^ row = grid->Rows[e->RowIndex];
        Result^ r = safe_cast<Result^>(row->Tag);
        if ((e->ColumnIndex == C_SCHEDULE && r->ScheduleConflict) || (e->ColumnIndex == C_FEE && (r->FeeConflict || r->ScheduleConflict))) {
            bool schedule = r->ScheduleConflict;
            ChoiceDialog^ dlg = gcnew ChoiceDialog(schedule ? L"탁송일정 고르기" : L"탁송비용 고르기", r->Plate,
                                                   schedule ? r->ScheduleCandidates : r->FeeCandidates, !schedule);
            if (dlg->ShowDialog(this) == DlgResult::OK && dlg->ChosenId >= 0) {
                ResetUndo();
                Rules::UseCandidate(r, schedule, dlg->ChosenId);
                RefreshRow(r);
                RenderFilters();
                SetStatus(r->Plate + L": 고른 기록으로 바꿨어요.");
            }
            return;
        }
        String^ text;
        if (e->ColumnIndex == C_AMOUNT) text = r->SlackPending ? L"확인 중" : r->HasAmount ? Rules::Plain(r->Amount) : L"";
        else if (e->ColumnIndex == C_FEE) text = r->HasFee ? Rules::Plain(r->Fee) : L"";
        else if (e->ColumnIndex == C_VAT) text = r->HasVat ? Rules::Plain(r->Vat) : L"";
        else { Object^ v = row->Cells[e->ColumnIndex]->Value; text = v == nullptr ? L"" : v->ToString(); }
        if (!text->Length) return;
        Clipboard::SetText(text);
        SetStatus(L"복사했어요: " + text);
    }

    // ───────────── 복사 ─────────────
    List<Result^>^ Picked() {
        List<Result^>^ list = gcnew List<Result^>();
        for each (DataGridViewRow^ row in grid->Rows) {
            Object^ v = row->Cells[C_PICK]->Value;
            if (v != nullptr && safe_cast<bool>(v)) list->Add(safe_cast<Result^>(row->Tag));
        }
        return list->Count ? list : nullptr;
    }

    bool HasResults() {
        if (results != nullptr) return true;
        MessageBox::Show(this, L"먼저 [차량 조회]를 눌러 주세요.", Text, MessageBoxButtons::OK, MessageBoxIcon::Information);
        return false;
    }

    void OnCopyPlates(Object^, EventArgs^) {
        if (!HasResults()) return;
        List<Result^>^ picked = Picked();
        List<Result^>^ rows = Rules::Unique(picked != nullptr ? picked : VisibleRows());
        if (!rows->Count) { SetStatus(L"현재 목록에 복사할 차량이 없어요."); return; }
        String^ text;
        if (String::Equals(filter, L"slack")) text = Rules::InquiryText(rows);
        else {
            List<String^>^ plates = gcnew List<String^>();
            for each (Result^ r in rows) plates->Add(r->Plate);
            text = String::Join(L"\n", plates);
        }
        Clipboard::SetText(text->Replace(L"\n", L"\r\n"));
        HashSet<String^>^ marked = gcnew HashSet<String^>();
        for each (Result^ r in rows) marked->Add(r->Plate);
        for each (Result^ r in results) if (marked->Contains(r->Plate)) r->Copied = true;
        for each (DataGridViewRow^ row in grid->Rows) PaintRow(row, safe_cast<Result^>(row->Tag));
        SetStatus(String::Format(L"차량번호 {0}대를 복사했어요.", rows->Count));
    }

private:
    // ───────────── 슬랙봇 답변 ─────────────
    static void CopyReply(Result^ to, Result^ from) {
        to->SlackReviewed = from->SlackReviewed; to->SlackPending = from->SlackPending;
        to->HasSlackAmount = from->HasSlackAmount; to->SlackAmount = from->SlackAmount;
        to->HasAmount = from->HasAmount; to->Amount = from->Amount;
        to->Status = from->Status; to->Meaning = from->Meaning;
    }

    void ResetUndo() {
        oldChecks->Clear();
        oldReplies->Clear();
        if (undoButton != nullptr) undoButton->Enabled = false;
    }

    void OnUndo(Object^, EventArgs^) {
        if (oldReplies->Count) {
            for each (KeyValuePair<Result^, Result^> entry in oldReplies)
                CopyReply(entry.Key, entry.Value);
            RenderAll();
        } else {
            for each (KeyValuePair<DataGridViewCell^, bool> entry in oldChecks)
                if (entry.Key->DataGridView == grid) entry.Key->Value = entry.Value;
        }
        ResetUndo();
        SetStatus(L"마지막 작업을 되돌렸어요.");
    }

    void OnSlack(Object^, EventArgs^) {
        if (!HasResults()) return;
        if (!slackBox->Text->Trim()->Length) { SetStatus(L"슬랙봇 답변을 붙여넣어 주세요."); return; }
        auto before = gcnew Dictionary<Result^, Result^>();
        for each (Result^ row in results) {
            if (!row->CInquiry) continue;
            Result^ snapshot = gcnew Result();
            CopyReply(snapshot, row);
            before->Add(row, snapshot);
        }
        SlackOutcome^ o = Rules::ApplySlackReplies(slackBox->Text, results);
        if (o->Applied) {
            RenderAll();
            oldReplies = before;
            undoButton->Enabled = true;
        }
        String^ msg = String::Format(L"{0}대에 답변을 반영했어요.", o->Applied);
        if (o->Issues->Count)
            MessageBox::Show(this, msg + L"\r\n\r\n확인할 줄:\r\n" + String::Join(L"\r\n", o->Issues), Text, MessageBoxButtons::OK, MessageBoxIcon::Warning);
        SetStatus(msg);
    }
};

} // namespace Delivery

# 탁송체크 (C# WinForms)

WorkTool 탁송체크와 같은 규칙으로, 탁송 3사 엑셀에서 차량별 주유비·탁송일정·탁송비용을 찾아 주는 Windows 프로그램이에요.
`DeliveryCheck.exe` 파일 하나만 받아서 실행하면 돼요 (Windows 10/11, .NET Framework 4.8).

## 쓰는 법
1. **차량목록**: 한 줄에 한 대씩 붙여넣어요. `2026-11-03 10:00  123가4567`처럼 날짜·시간이 붙은 줄도 돼요.
2. **업체 파일**: 한빛탁송·오픈마일·렌톡에서 받은 `.xlsx`를 [파일 추가] 하거나 끌어다 놓아요.
   열기 암호가 걸린 파일은 암호를 물어봐요 (저장하지 않아요).
3. **차량 조회**를 눌러요.
4. 위쪽 단추로 걸러 봐요: 전체 · 금액 확인 · 진행 중 · 제주 출발 · 캐리어탁송 · 렌톡 문의 · 슬랙 답변 · 확인 필요
5. 노란 줄의 **선택 필요** 칸을 두 번 누르면 일정·탁송비용이 여러 개일 때 맞는 기록을 골라요.
6. 렌톡 문의 답변은 아래 칸에 `차량번호 - 금액`(X = 0원, 확인중 = 대기)으로 붙여넣고 [답변 반영]을 눌러요. 여러 금액이 `1,000 / 2,000 = 3,000`으로 오면 `=` 뒤 합계를 반영해요.
7. **차량번호 복사**: 체크한 줄이 있으면 체크한 줄만 복사해요.
   렌톡 문의 목록에서는 제주 출발 차량과 캐리어탁송 차량을 제외하고 `[일반차량]`으로 복사해요.

다른 칸은 두 번 누르면 값이 복사돼요 (숫자는 쉼표 없이). '완료' 체크는 업무 정리용 표시예요.

## 규칙 (WorkTool과 같아요)
| 업체 | 주유비용/충전비용 | 탁송일정 | 탁송비용 |
|---|---|---|---|
| 한빛탁송 (A) | 주유/부대비용 총액 · 빈칸은 0원 | K열 + L열 | AP열 |
| 오픈마일 (B) | 주유비 · 빈칸은 미입력 | C열 | U열 |
| 렌톡 (C) | 없음 → 슬랙봇 문의 | D열 | S열 |

- 같은 차량의 기록이 여러 개면 업체와 상관없이 탁송일자가 가장 최신인 기록을 써요.
- 그 기록이 탁송완료일 때만 금액을 확정하고, 10원 단위로 반올림해요. 부가세는 탁송비용의 10%.
- 렌톡 J열이 Y면 캐리어탁송(문의 제외), N이면 일반탁송, 비어 있으면 '확인 필요'.
- 업체는 제목 줄의 항목 이름으로 알아봐요. 한 파일 최대 40MB, 한 시트 최대 100,000행.
- 결과를 파일로 저장하는 기능은 없어요. 필요한 값은 복사해서 써요.

## 빌드
C# · WinForms · .NET Framework 4.8 (Windows 10/11에 기본으로 들어 있어요). 외부 라이브러리 없이 exe 하나로 동작해요.

필요: [.NET SDK](https://dotnet.microsoft.com/download) (8 이상)

```bat
build.bat
```
결과: `bin\Release\DeliveryCheck.exe`

### 자체 시험
```bat
bin\Release\DeliveryCheck.exe --selftest tests\fixtures test-out
```
`test-out\selftest.log`에 결과가 남아요. 조회 결과 전 항목을 탭 구분 글로 만들어 WorkTool 원본 JS 규칙으로 만든 `tests\expected_export.txt`와 한 글자도 다르지 않아야 통과해요.
시험 파일은 `tests\make_fixtures.py`로 만들어요 (`a_hanbit_encrypted.xlsx` 암호: `fixture-password`).

## 릴리스
main에 코드를 올리면 GitHub Actions가 빌드·자체 시험·실행 확인을 하고, `VERSION`의 릴리스가 아직 없으면 만들어요.
새 버전을 내려면 `VERSION`을 올려요.

## 파일
- `src/Rules.cs` — 조회 규칙 (WorkTool dispatch.js 이식)
- `src/MainForm.cs` — 화면
- `src/XlsxReader.cs` — .xlsx 읽기
- `src/Crypto.cs` — 암호 걸린 엑셀 풀기 (Agile · Standard)
- `src/SelfTest.cs` — 자체 시험
- `assets/app.ico` — 아이콘 (`assets/make_icon.py delivery assets/app.ico`로 다시 만들 수 있어요)

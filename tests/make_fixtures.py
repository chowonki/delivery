# 자체 시험용 업체 파일(오픈마일 B · 렌톡 C)을 만들어요. a_hanbit_encrypted.xlsx는 WorkTool 시험 파일(암호 fixture-password)이에요.
import datetime, os, openpyxl
here = os.path.join(os.path.dirname(os.path.abspath(__file__)), 'fixtures')

def sheet(rows, width):
    wb = openpyxl.Workbook(); ws = wb.active; ws.title = '조회 결과'
    for r in rows:
        ws.append(list(r) + [None] * (width - len(r)))
    return wb

def put(row, col, value):
    row = list(row) + [None] * (col + 1 - len(row)); row[col] = value; return row

# 오픈마일(B): C열 탁송일정, U열(20) 탁송비용
head = put(['차량번호', '상태', '탁송일시', '주유비', '출발지'], 20, '탁송비용')
b = [head,
     put(['12나3456', '탁송완료', datetime.datetime(2026, 11, 24, 9, 30), 12345, '서울 강남구'], 20, 40000),
     put(['34다5678', '탁송중', '2026. 11. 26. 오후 2:20', None, '부산'], 20, None),
     put(['90바1111', '탁송완료', '2026-11-20 08:00', 5000, '대전'], 20, 30000),
     put(['90바1111', '탁송완료', '2026-11-22 13:00', 7000, '대전'], 20, 35000),
     put(['22아3333', '완료', '2026-11-21', None, '광주'], 20, 25000),
     ['합계', '', '', 24345]]
sheet(b, 21).save(os.path.join(here, 'b_openmile.xlsx'))

# 렌톡(C): D열 출발시각, J열(9) 캐리어, S열(18) 탁송비용
head = put(put(['출발지 차량번호', '운행상태', '출발지 주소(현재차량 상세위치)', '출발시각'], 9, '캐리어'), 18, '탁송비')
c = [['렌톡 탁송 내역'], head,
     put(put(['56라7890', '운행완료', '제주특별자치도 제주시 연동', '2026-11-23 11:00'], 9, 'N'), 18, 60000),
     put(put(['78마1234', '운행완료', '서울 중구', '2026-11-23 12:00'], 9, 'Y'), 18, 70000),
     put(put(['44자5555', '운행완료', '경기 수원시', '2026-11-23 15:00'], 9, ''), 18, 0)]
sheet(c, 19).save(os.path.join(here, 'c_rentok.xlsx'))
# 제목에 공백, 차량번호에 공백·전각 숫자가 섞인 오픈마일 파일
b2 = [put(['차량 번호', '상태 ', '탁송일시', '주유비', '출발지'], 20, '탁송비용'),
      put(['12 나 3456', '탁송완료', '2026-11-24 09:30', 12345, '서울'], 20, 40000),
      put(['３４다５６７８', '탁송완료', '2026-11-25 10:00', '5,000원', '부산'], 20, '30,000')]
wb = openpyxl.Workbook(); ws = wb.active; ws.title = '시트1'
for r in b2: ws.append(r)
wb.save(os.path.join(here, 'b_openmile_header_spaces.xlsx'))
print('ok')

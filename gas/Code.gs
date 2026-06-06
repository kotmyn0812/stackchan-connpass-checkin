const SHEET_NAME = 'checkins';
const APPLICANT_SHEET_NAME = '申込者';

function doPost(e) {
  return handleRequest_(parsePostPayload_(e));
}

function doGet(e) {
  return handleRequest_(parseGetPayload_(e));
}

function handleRequest_(payload) {
  try {
    const sheet = getSheet_();
    const info = lookupApplicantInfo_(payload.checkin_no);

    sheet.appendRow([
      new Date(),
      payload.event_id || '',
      payload.checkin_no || '',
      payload.middle_id || '',
      payload.qr_url || '',
      info.participant_name || '',
      info.user_id || '',
      info.ticket_name || '',
      info.status || '',
      info.error || '',
    ]);

    return json_({
      status: 'ok',
      participant_name: info.participant_name || '',
      user_id: info.user_id || '',
      message: info.error || '',
    });
  } catch (err) {
    return json_({
      status: 'error',
      message: String(err && err.stack ? err.stack : err),
    });
  }
}

function setupSheet() {
  const sheet = getSheet_();
  sheet.clear();
  sheet.appendRow([
    '受付時刻',
    'イベントID',
    '受付番号',
    'middle_id',
    'QR URL',
    '参加者名',
    'ユーザーID',
    '参加枠',
    '取得状態',
    'エラー',
  ]);
}

function parsePostPayload_(e) {
  if (!e || !e.postData || !e.postData.contents) {
    throw new Error('No POST body');
  }
  return JSON.parse(e.postData.contents);
}

function parseGetPayload_(e) {
  const p = (e && e.parameter) || {};
  return {
    event_id: p.event_id || '',
    middle_id: p.middle_id || '',
    checkin_no: p.checkin_no || '',
    qr_url: p.qr_url || '',
  };
}

function getSheet_() {
  const ss = SpreadsheetApp.getActiveSpreadsheet();
  let sheet = ss.getSheetByName(SHEET_NAME);
  if (!sheet) {
    sheet = ss.insertSheet(SHEET_NAME);
    sheet.appendRow([
      '受付時刻',
      'イベントID',
      '受付番号',
      'middle_id',
      'QR URL',
      '参加者名',
      'ユーザーID',
      '参加枠',
      '取得状態',
      'エラー',
    ]);
  }
  return sheet;
}

function lookupApplicantInfo_(checkinNo) {
  const key = normalize_(checkinNo);
  if (!key) {
    return { status: 'skipped', error: 'checkin_no is empty' };
  }

  const ss = SpreadsheetApp.getActiveSpreadsheet();
  const sheet = ss.getSheetByName(APPLICANT_SHEET_NAME);
  if (!sheet) {
    return { status: 'applicant_sheet_missing', error: `Sheet not found: ${APPLICANT_SHEET_NAME}` };
  }

  const values = sheet.getDataRange().getDisplayValues();
  if (values.length < 2) {
    return { status: 'applicant_sheet_empty', error: `${APPLICANT_SHEET_NAME} has no data` };
  }

  const headers = values[0].map((header) => normalizeHeader_(header));
  const checkinIndex = headers.indexOf('受付番号');
  const displayNameIndex = headers.indexOf('表示名');
  const userNameIndex = headers.indexOf('ユーザー名');
  const ticketNameIndex = headers.indexOf('参加枠名');
  const statusIndex = headers.indexOf('参加ステータス');
  const attendanceIndex = headers.indexOf('出欠ステータス');

  if (checkinIndex < 0) {
    return { status: 'checkin_column_missing', error: '受付番号 column not found' };
  }

  for (let row = 1; row < values.length; row++) {
    if (normalize_(values[row][checkinIndex]) !== key) {
      continue;
    }

    const participantName = valueAt_(values[row], displayNameIndex) || valueAt_(values[row], userNameIndex);
    return {
      status: 'ok',
      participant_name: participantName,
      user_id: valueAt_(values[row], userNameIndex),
      ticket_name: valueAt_(values[row], ticketNameIndex),
      error: [
        valueAt_(values[row], statusIndex),
        valueAt_(values[row], attendanceIndex),
      ].filter(Boolean).join(' / '),
    };
  }

  return { status: 'not_found', error: `受付番号 ${key} was not found in ${APPLICANT_SHEET_NAME}` };
}

function normalizeHeader_(value) {
  return String(value || '').replace(/^\uFEFF/, '').trim();
}

function normalize_(value) {
  return String(value || '').replace(/^\uFEFF/, '').trim();
}

function valueAt_(row, index) {
  return index >= 0 ? String(row[index] || '').trim() : '';
}

function json_(obj) {
  return ContentService
    .createTextOutput(JSON.stringify(obj))
    .setMimeType(ContentService.MimeType.JSON);
}

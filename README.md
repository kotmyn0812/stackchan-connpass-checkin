# stackchan-connpass-checkin

市販のStackChan / M5Stack CoreS3でconnpass受付票のQRコードを読み取り、Googleスプレッドシートに受付記録を残すPlatformIOプロジェクトです。

## Features

- CoreS3内蔵カメラでconnpass受付票QRを読み取り
- QR URLから `event_id` / `middle_id` / `checkin_no` / `qr_url` を抽出
- Google Apps Script Webアプリへ送信
- スプレッドシート上の `申込者` シートと `受付番号` で照合
- `表示名` / `ユーザー名` / `参加枠名` を受付ログへ保存
- StackChanの画面表示、音声案内、受付完了音声
- 待機中のランダムモーション

## Hardware

- StackChan
- M5Stack CoreS3
- Wi-Fi環境

## Software

- PlatformIO
- Arduino framework
- Google Apps Script
- Google Sheets

## Setup: Firmware

1. このリポジトリをPlatformIOで開きます。
2. 設定ファイルを作ります。

```bash
cp include/config.example.h include/config.h
```

3. `include/config.h` を編集します。

```cpp
static const char *WIFI_SSID = "YOUR_WIFI_SSID";
static const char *WIFI_PASSWORD = "YOUR_WIFI_PASSWORD";
static const char *GAS_URL = "https://script.google.com/macros/s/YOUR_DEPLOYMENT_ID/exec";
```

4. PlatformIOでBuild / Uploadします。

`include/config.h` は `.gitignore` に入っています。Wi-Fi情報やGAS URLを公開リポジトリにコミットしないでください。

## Setup: Google Sheets

スプレッドシートに以下のシートを用意します。

### `申込者`

connpassの参加者CSVをそのまま貼り付けます。最低限、以下の列が必要です。

- `受付番号`
- `表示名`
- `ユーザー名`
- `参加枠名`

connpass CSVの例:

```text
参加枠名,ユーザー名,表示名,...,受付番号
一般参加,sample_user,山田 太郎,...,7000001
```

### `checkins`

GASが自動作成できます。手動で作る必要はありません。

## Setup: Google Apps Script

1. スプレッドシートから `拡張機能` → `Apps Script` を開きます。
2. [gas/Code.gs](gas/Code.gs) の内容を貼り付けます。
3. `setupSheet()` を一度実行します。
4. `デプロイ` → `新しいデプロイ` を選びます。
5. 種類は `ウェブアプリ` を選びます。
6. 設定例:
   - 次のユーザーとして実行: `自分`
   - アクセスできるユーザー: `全員`
7. デプロイ後に表示されるWebアプリURLを `include/config.h` の `GAS_URL` に入れます。

GASコードを変更した場合は、`デプロイを管理` から新しいバージョンとして再デプロイしてください。

## How It Works

1. StackChanがQRコードを読み取ります。
2. QR URLから受付番号を抽出します。
3. GAS WebアプリへGETリクエストで送信します。
4. GASが `申込者` シートの `受付番号` を検索します。
5. 一致した行の表示名などを `checkins` シートへ追記します。

## Spreadsheet Output

`checkins` シートには以下の列が出力されます。

- 受付時刻
- イベントID
- 受付番号
- middle_id
- QR URL
- 参加者名
- ユーザーID
- 参加枠
- 取得状態
- エラー

## Notes

- connpassへGASから直接アクセスして名前を取得する方式ではありません。
- 参加者名は、事前に貼り付けたconnpass CSVの `受付番号` と照合して取得します。
- QR読み取りの向き補正として `mirror-x` / `normal` / `mirror-y` / `rotate-180` を順に試します。
- ライセンスはMIT Licenseです。

## Audio Assets

音声は macOS 標準の `say` コマンドで生成した定型文音声をWAV化し、Cヘッダとして同梱しています。

- `src/audio/prompt_wav.h`
- `src/audio/read_wav.h`
- `src/audio/complete_wav.h`

音声データはこのリポジトリのMIT Licenseに含めて配布します。

## License

MIT Licenseです。詳細は [LICENSE](LICENSE) を参照してください。

## Troubleshooting

### `POST Failed` / `HTTP code` が200以外になる

- `GAS_URL` が `/exec` で終わるWebアプリURLか確認してください。
- GASを新しいバージョンで再デプロイしてください。
- Webアプリのアクセス権限が `全員` になっているか確認してください。

### 参加者名が空になる

- `申込者` シート名が正しいか確認してください。
- `受付番号` 列が存在するか確認してください。
- CSV貼り付け時にヘッダー行が消えていないか確認してください。
- QRから読んだ受付番号がCSV内に存在するか確認してください。

### QRが読めない

- スマホ画面の明るさを上げてください。
- QRを画面中央に大きめに映してください。
- 10〜20cm程度の距離から試してください。

## Restore Factory Firmware

M5Burnerから以下を焼くと出荷状態に戻せます。

- Device Type: `STACKCHAN`
- Firmware: `StackChan-UserDemo`
- Version: `v1.4.1`

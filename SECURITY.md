# セキュリティと重大障害の報告

脆弱性、通知・設定などの情報漏えい、標準タスクバーが復旧しない重大障害は、GitHub の **Security → Report a vulnerability** が利用できる場合はそこで報告してください。利用できない場合は、招待を受けた際の非公開の連絡経路でリポジトリ管理者に連絡してください。

- 版またはコミット、Windows ビルド、影響、最小の再現手順、復旧操作と結果を記載します。再現には試験用通知などの合成データを使います。
- API キー、トークン、パスワード、署名証明書・秘密鍵、通知本文、個人設定、ローカルパス、位置情報を添付から除きます。ダンプにはメモリ上の情報が含まれるため、最初は該当箇所を伏せた最小限のログを共有します。
- タスクバーの操作に支障がある場合は、まず単独の `--restore-windows` などで復旧します。 [復旧手順](docs/recovery.md)
- 認証情報を誤って共有した場合は、管理者に共有先と対象ファイルを伝え、該当する認証情報を失効・再発行します。報告文に値を貼り付けないでください。

管理者は再現、影響範囲、暫定復旧、修正・開示時期を報告者と非公開で確認します。一般の不具合は [Issue フォーム](https://github.com/tstyr/Luardex/issues/new/choose) を利用できます。

## In English

Please report vulnerabilities, leaks of notifications or settings, and cases where the standard taskbar does not come back in private: use **Security → Report a vulnerability** on GitHub if it is offered. If it is not, open an issue that only asks for a private contact, without details.

Include the version or commit, the Windows build, the impact, the smallest steps to reproduce and what you did to recover. Use made-up data, and leave out keys, tokens, passwords, the text of notifications, personal settings, local paths and locations. If the taskbar is missing, run `Luardex.exe --restore-windows` first ([recovery](docs/recovery.md), in Japanese).

# Milkman 🥛

> ChatGPT Plus / OpenCode Go / Command Code 用量浮窗 —— 不打开网页也能看到还剩多少额度

![界面预览](docs/screenshot.png)

Windows 专用的 WinForms 常驻浮窗：无边框、半透明、屏幕顶部吸附，鼠标靠近展开，双击钉住。源码按职责分成 [Layout.cs](Layout.cs)（布局几何）、[Core.cs](Core.cs)（配置与取数）、[Ui.cs](Ui.cs)（版式与自绘）、[Form.cs](Form.cs)（窗口行为）四个文件，编译产物仍是单个 EXE，用系统自带的 `csc.exe` 编译，不依赖 SDK 或第三方包。

## 功能

- **ChatGPT / Codex**：自动发现 DSH Codex 插件及 Codex CLI 的账号，每份订阅单独显示。按服务端返回的窗口（5h / 周 / 审查）分段展示；成功响应有其他额度窗口但暂时缺少 5h 时显示 `5h ∞`
- **OpenCode Go**：支持多个账户；每个账户 5h / 周 / 月三条用量，账户级计数与其他设备一致
- **Command Code（GOAT 等套餐）**：5h / 周两个滚动窗口加月度 credits；配置里没有这一段时整块隐藏
- 屏幕顶部吸附 + 缓出动画 + 双击 Pin
- 固定开机自启；窗口位置与吸附状态持久化
- 独立刷新：ChatGPT、每个 Go 账户与 Command Code 互不等待；失败只暂停自身并保留旧数据，点对应“重试”恢复
- 原生置顶丢失后自动恢复，不抢前台焦点

## 数据源

| 订阅 | 端点 | 凭据 |
|---|---|---|
| ChatGPT / Codex | `chatgpt.com/backend-api/wham/usage`（非官方） | 只读使用 DSH 或 Codex CLI 的访问令牌与账号 ID。登录、授权续期和凭据写入由原应用负责 |
| OpenCode Go | `opencode.ai/zen/go/v1/usage` | `OpenCodeAccounts[].Key`（Console API key）；回退 OpenCode 1 `auth.json` 里的 `opencode-go.key` |
| Command Code（GOAT 等套餐） | `api.commandcode.ai/alpha/billing/credits`（CLI `/usage` 用的内部接口） | `CommandCode.Key`（Studio → API keys，`user_` 开头）；套餐与月度周期另取 `/alpha/billing/subscriptions` |

## 系统要求

- Windows 10 / 11
- .NET Framework 4.x（系统自带，无需安装 SDK）

## 编译与运行

```bat
build.bat
```

产物为 `%LOCALAPPDATA%\Milkman\Milkman.exe`，双击即可运行。程序每次启动都会登记开机自启。

程序与窗口使用内嵌的多尺寸图标，无需额外携带图标文件。图标源文件为 [app.svg](<app.svg>)，编译使用 [app.ico](<app.ico>)。

在 WSL 中手动编译（`/out` 必须是 Windows 本地路径，不能是 `\\wsl.localhost\...`）：

```bash
/mnt/c/Windows/Microsoft.NET/Framework64/v4.0.30319/csc.exe /nologo /target:winexe /platform:anycpu \
  /r:System.dll /r:System.Core.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll \
  /codepage:65001 /win32icon:"$(wslpath -w app.ico)" /out:"C:\path\to\Milkman.exe" "$(wslpath -w Layout.cs)" "$(wslpath -w Core.cs)" "$(wslpath -w Ui.cs)" "$(wslpath -w Form.cs)"
```

## 配置

`%LOCALAPPDATA%\Milkman\config.json`：

```json
{
  "OpenCodeAccounts": [
    { "Name": "个人", "Key": "oc_sk_...", "AuthPath": "" }
  ],
  "CommandCode": { "Name": "主账号", "Key": "user_..." },
  "ChatGptAuthPath": "",
  "DshCredentialsPath": "",
  "RefreshSeconds": 60,
  "Docked": true,
  "Monitor": "\\\\.\\DISPLAY2",
  "OffsetX": 777,
  "OffsetY": 222
}
```

- `RefreshSeconds`：刷新间隔，默认 60 秒；非正值或无法换算为计时器毫秒值的间隔回落到默认值
- `ChatGptAuthPath`：Codex CLI 授权文件；留空用 `%USERPROFILE%\.codex\auth.json`，填了只认指定的 CLI 文件。
- `DshCredentialsPath`：可选的 DSH 凭据文件路径。留空时，如果 `ChatGptAuthPath` 以 `\.codex\auth.json` 结尾，先查同一用户目录的 `.dsh\.credentials.yaml`（包括 WSL），再查 Windows 的 `%USERPROFILE%\.dsh\.credentials.yaml`。指定后只查这个 DSH 文件。仅在 WSL 使用 DSH 时，可填 `\\wsl.localhost\<发行版>\home\<用户>\.dsh\.credentials.yaml`，写进 JSON 时每个 `\` 要写成 `\\`。无需另外登录 CLI。
- `OpenCodeAccounts`：账户列表，每个账户在浮窗中是一个三行区块；留空数组 `[]` 会隐藏 OpenCode Go 区块
- `Name`：显示名称
- `Key`：OpenCode Go 的 API key（Console → Account › Personal API keys，`oc_sk_` 开头）。OpenCode 2 把凭据存进本地数据库、不再更新 `auth.json`，所以推荐直接填这里
- `AuthPath`：OpenCode 1 的 `auth.json` 路径；`Key` 为空时从中读取 `opencode-go.key`
- `CommandCode`：Command Code 订阅（GOAT / Pro 等）；整段删掉或写成 `null` 会隐藏该区块
- `CommandCode.Key`：Studio → API keys 创建的 key（`user_` 开头），CLI 与 Provider API 同一把；`Name` 只是显示名
- `Monitor` / `OffsetX` / `OffsetY`：窗口所在显示器（设备名）和相对该屏左上角的偏移，由程序自动维护；换分辨率或缩放后仍然有效。`Monitor` 为空或显示器已不存在时回到主屏
- `Docked`：是否吸附收起，由程序自动维护

`config.json` 必须是标准 JSON：程序只接受标准语法，单引号、无引号键之类的宽松写法会被拒绝。解析失败时程序回落到默认配置，并把原文件备份为 `config.json.bad`，避免原配置被静默覆盖。

配置里**完全没有** `OpenCodeAccounts` 字段时（例如首次运行），程序会探测本机 OpenCode 1 的 `%LOCALAPPDATA%\opencode\auth.json` 和 `~/.local/share/opencode/auth.json`；写成空数组 `[]` 则不探测、直接隐藏 Go 区块。

## 使用

- 每次启动后点一次「获取用量」（或直接悬浮展开吸附的窗口），同时加载 ChatGPT、所有已配置的 Go 账户和 Command Code；成功的来源定时刷新，失败的来源点本行「重试」
- 收起成提示条期间不轮询、不取数；重新展开时若数据缺失或已过期会立刻补取一次，所以放很久再打开也不会是空的
- 鼠标移到屏幕顶部提示条上展开，移开自动收起
- 拖到屏幕顶吸附；往下拖离取消吸附
- 吸附状态下双击切换「钉住」，钉住后不自动收起
- 右上角 `✕` 退出程序
- 前台是全屏视频/游戏时不自动弹出

## 维护

- **换 Go key**：在 Console 重新创建后更新 `config.json` 里的 `Key`，重启浮窗生效（配置只在启动时读取）
- **换 Command Code key**：Studio 重新生成后更新 `CommandCode.Key`，重启浮窗生效
- **OpenCode 1 用户**：把 `AuthPath` 指向 `auth.json` 即可，不需要 `Key`
- **增删 ChatGPT 账号**：在 DSH 的「设置 → Codex 订阅 → 开始」中操作即可。首次取数、每次展开和可见时的刷新周期都会重新发现账号，包括未切换到的账号。重复登录的同一订阅只查一次，优先使用有效的 DSH 凭据。当前支持 DSH Codex 订阅插件 3.3.0 写出的 v1 块格式，不支持任意手写 YAML。
- **等待续期**：已过期的访问令牌不发请求。收到 401 时重读本地凭据；令牌未变时只在本地检查，不向服务端反复重试。保留上次成功数据，原应用更新令牌后自动恢复；也可点「重试」立即检查。原应用没有续期时，请在对应应用中检查登录状态。Milkman 不调用 OAuth 续期接口、不写授权文件、不切换当前账号。

## 启动开销与回归检查

JSON 读写使用 [Core.cs](<Core.cs>) 中的轻量值树实现，不加载 ASP.NET 序列化组件。配置已明确 Go 账户列表时不再探测 Go 默认认证路径；自启注册表值未变化时不重复写入。首次取数（点「获取用量」，或吸附状态下第一次展开）之前，不初始化网络 TLS、不发用量请求、不启动定时刷新或倒计时重绘。吸附静止时每 100 ms 检查一次鼠标位置，滑动动画保持 30 ms 步进。收起成 5 px 提示条期间定时刷新停表，不会在没人看的时候持续联网。

在 Windows 中运行：

```bat
tests\run.bat
```

[JsonRegression.cs](<tests/JsonRegression.cs>) 使用合成数据检查配置兼容性（含空值回落、账户 null 过滤）、授权 JSON 未知字段与数字精度、非法输入、并发读写、DSH 多账号发现、去重、只读查询与续期后恢复、各来源的首次取数与失败重试状态、版式对齐规则，以及与原序列化器的差分结果；不读取真实认证文件、不请求 API。测试程序才会引用旧序列化组件作为对照，正式程序不依赖它。

界面改动可以先用 [StateShots.cs](<tests/StateShots.cs>) 离屏渲染各个状态再上桌面确认，它不显示窗口、不请求网络。除了启动、获取中、成功、失败、部分失败，还覆盖了段数 1/3、超长账户名、超长错误原因、满额与无穷占位这些边界：

```bat
"%WINDIR%\Microsoft.NET\Framework64\v4.0.30319\csc.exe" /nologo /codepage:65001 /target:exe /main:StateShots /r:System.dll /r:System.Core.dll /r:System.Drawing.dll /r:System.Windows.Forms.dll /out:%TEMP%\StateShots.exe Layout.cs Core.cs Ui.cs Form.cs tests\StateShots.cs
%TEMP%\StateShots.exe %TEMP%\milkman-states
```

（`csc.exe` 不在 PATH 里，要用上面那个全路径；输出目录不存在时程序会自己创建。）

想看真实运行效果时用场景验收脚本：它会真正启动浮窗，按常见用法驱动（首次启动、等待点击、获取中、成功、失败、吸附收起与展开），逐个截图。数据目录通过 `MILKMAN_DATA_DIR` 指向临时目录，不碰真实配置；自启项会先备份再还原。

```bat
powershell -NoProfile -ExecutionPolicy Bypass -File tests\scenarios.ps1 -OutDir %TEMP%\milkman-scn
```

## 已知限制

- `wham/usage` 是非官方端点，可能随 OpenAI 调整
- OpenCode Go 用量接口没有公开文档，字段变化时可能需要适配
- Command Code 的 `/alpha/*` 是 CLI 内部接口，同样没有公开文档；月度总量在服务端没返回 `monthlyCreditsGranted` 时按套餐表估算（GOAT = 70 credits），未知套餐的月度条显示 `—`
- `config.json` 中的 key 为明文（与 OpenCode 1 的 `auth.json` 相同），不要提交到仓库或分享
- 仅支持 Windows

## 参考项目

- [DeepSeekTimeline](https://github.com/Jerry2262/DeepSeekTimeline) — 版式与交互模板
- [openusage](https://github.com/robinebers/openusage) — Codex 凭据刷新与 Go 用量取数参考

## License

[MIT](LICENSE)

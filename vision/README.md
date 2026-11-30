# PoolAssist —— 手机独立运行的桌球辅助（不越狱、不接电脑）

手机装上这个 App 就够了。它不需要碰游戏包、不需要解密 IPA、不需要知道游戏用什么引擎 ——
它靠**系统级屏幕广播**看画面，自己找球算杆，用**画中画悬浮窗**把指引显示在游戏上面。

```
 ┌─────────────── 手机上的两个东西 ───────────────┐
 │                                                │
 │  ① 广播扩展（PoolAssist 广播）                  │
 │     拿到整屏画面 → 纯 C++ 找球 → 算杆          │
 │              ↓ App Group 共享状态              │
 │  ② 主 App（画中画雷达）                        │
 │     400x240 小窗浮在游戏上：台面缩略图          │
 │     + 白线(母球方向) + 绿圈(假想球)            │
 │     + 黄线(入袋) + 切角 + 力度条               │
 └────────────────────────────────────────────────┘
```

零第三方依赖：找球是纯 C++（`PoolDetect.cpp`，色差图 + 连通域 + 圆度过滤），
算杆是纯 C++（`../shared/PoolAim.hpp`，假想球 + 摩擦力度模型）。
**不用 OpenCV、不用 CocoaPods**，构建一次过。

---

## 一、先查一件事：你的 iOS 版本

设置 → 通用 → 关于本机 → 软件版本。

| 版本 | 走法 |
|---|---|
| **14.0 – 16.6.1** 或 **17.0** | 装 **TrollStore**，之后永久签名、不用 Apple ID、不会 7 天过期。最省事 |
| 其他版本 | 用 **Sideloadly + Apple ID** 签名，免费账号 7 天续签一次（AltStore 可自动续） |

TrollStore 支持情况随时变，搜「TrollStore 支持版本」看你当前版本。

---

## 二、弄出 IPA（都不需要 Mac 硬件）

两个包已经打好，放在桌面：

| 文件 | 给谁用 |
|---|---|
| `PoolAssist-codemagic.zip` | Codemagic 上传用（含 `codemagic.yaml`） |
| `PoolAssist-github.zip` | GitHub 仓库上传用（含 `.github/workflows/build-ipa.yml`） |

> ZIP 里的路径已统一成正斜杠，Windows 自带压缩会写反斜杠导致 Mac 上解压错乱，所以用
> `tools/make_upload_zip.py` 打的包。要重新打包：`python tools/make_upload_zip.py --target codemagic --out 路径`

### 路 A：Codemagic（你已经注册好了，走这条）

1. Codemagic 里 **Add application** → 选 **Other** → **Upload project** → 传 `PoolAssist-codemagic.zip`
2. 进应用 → 选工作流 **PoolAssist unsigned IPA**
3. 点 **Start new build**
4. 等 8~15 分钟（第一次要装 XcodeGen、生成工程、编 App + 广播扩展）
5. 构建详情页底部 **Artifacts** → 下载 `PoolAssist-unsigned.ipa`

构建日志里会打印 `--- 广播扩展是否内嵌 ---`，看到 `PoolAssistBroadcast.appex` 就说明扩展装进去了。

### 路 B：GitHub Actions（Codemagic 也卡时用）

1. github.com → **New repository** → 名字 `poolassist` → **Public** → Create
2. **Add file → Upload files** → 把 `PoolAssist-github.zip` 解压出来的三样东西（`.github`、`vision`、`shared`）全选拖进去 → Commit
3. 仓库 **Actions** 标签 → 左侧 `build-ipa` → **Run workflow**
4. 等 6~10 分钟 → 那次运行页面底部 **Artifacts** → 下 `PoolAssist-unsigned-ipa`

### 路 C：租一台国内云 Mac（15 分钟搞定，花点钱）

按小时租 Mac mini（搜「云 Mac 租用」，20~60 元/小时），远程桌面进去：

```bash
brew install xcodegen
cd 到解压后的 vision 目录
xcodegen generate
open PoolAssist.xcodeproj
```

Xcode 里登录 Apple ID → 选 iPhone 真机 → Run。连 Sideloadly 都省了。

---

## 三、装到手机上

### TrollStore（iOS 版本在支持区间）

把 `PoolAssist-unsigned.ipa` 传到手机（AirDrop / 网盘 / 文件 App），用 TrollStore 打开安装。永久有效。

### Sideloadly（通用）

Windows 上操作：

1. 装 [iTunes](https://www.apple.com/itunes/)（必须装，提供驱动）+ [Sideloadly](https://sideloadly.io/)
2. 手机连 USB，信任电脑
3. Sideloadly 里选 `PoolAssist-unsigned.ipa`，填你的 Apple ID，Start
4. 手机：设置 → 通用 → VPN 与设备管理 → 信任你的开发者证书
5. 免费账号 7 天有效，到期重复第 3 步；或装 AltStore 自动续签

App Group（`group.com.demo.poolassist`）需要签名时带上，Sideloadly 会自动处理描述文件里的 App Group。如果你用自己的开发者证书、App Group 里没有这一项，把 `Shared.swift` 里的 `appGroup` 改成你描述文件里已有的那个：

```swift
static let appGroup = "group.你的团队ID.poolassist"
```

同时改 `vision/project.yml` 里两处 entitlements 的 App Group，然后重新构建。

---

## 四、用起来

1. 打开 **PoolAssist** → 点 **① 开启画中画瞄准面板**
   - 画中画窗口出现，先随便显示「等待广播…」
2. 下拉控制中心 → **长按「屏幕录制」** → 选 **PoolAssist 广播** → **开始录制**
   - 注意是长按，不是点一下
3. 切回游戏，横屏铺满
   - 画中画窗口会一直浮在最上面，可以拖到不挡球的位置
4. 看雷达：
   - **白线** = 母球该走的方向
   - **绿圈** = 假想球位置，母球球心要撞到这个点
   - **黄线** = 目标球该往哪个袋走，黄点是袋口
   - 顶部 `切角 17.0° 力度 0.25` = 照着把球杆拨到同方向、给 25% 劲
   - 底部橙条是力度指示
5. 打完一杆球在动时，雷达会自动刷新下一杆的最优解

主 App 界面里有一行状态：`✓ 球 12  切角 17.0°  力度 0.25`，红了就是这个原因没算出来（比如球数不足、无解）。

---

## 五、调参（在 `BroadcastUpload.swift` 里）

| 变量 | 默认 | 作用 |
|---|---|---|
| `analyzeEvery` | 8 | 每 8 帧分析一次；卡就调大、慢就调小 |
| `minR = fh * 0.008` | — | 球半径下限（按帧高比例）；小球看不见就调小到 0.006 |
| `maxR = fh * 0.028` | — | 球半径上限；把球杆当成球就调小 |

找球算法本身的参数在 `PoolDetect.hpp` 的 `Options`：

| 参数 | 默认 | 什么时候改 |
|---|---|---|
| `threshold` | 70 | 台呢花里胡哨漏球 → 调小到 50；误检多 → 调大到 90 |
| `minFill` | 0.52 | 球被高光切碎 → 调到 0.45 |
| `pocketScale` | 1.9 | 袋口还是被当球 → 调到 2.4 |
| `mergeSplit` | true | 同一个球出现两个圈 → 保持 true |

---

## 六、为什么是画中画，不是全屏透明叠加

iOS 不给普通 App「在自己窗口以外绘图」的权限。不注入游戏进程的话，能浮在别的 App 上面的只有：

| 手段 | 能显示什么 | 结论 |
|---|---|---|
| **画中画（本方案）** | 任意视频画面，最大约屏幕 1/3 | 够用，做成雷达 |
| 灵动岛 / 实时活动 | 只有极小一块文字 | 只能显示两个数字，位置不够画线 |
| 通知横幅 | 文字 | 一闪就没 |
| 悬浮窗 | — | 需要注入，需解密 IPA |

所以这个 App 的形态就是「旁边一块雷达」：你看雷达上的白线方向，把游戏里的球杆拨到一致。
对准靠的是**同一方向的视觉对齐**，不是把线画在游戏画面上。

如果你后来搞到了解密 IPA，仓库里 `tweak/` 那套会把线**直接画在游戏台面上 + 自动出手**，那个是另一个层级。

# 棋盘伙伴素材来源

## 随软件分发的原创素材

| 来源 ID | 内容 | 用途与处理 |
| --- | --- | --- |
| `gomoku-original` | 纸兔与溪獭，由本项目绘制 | 纸兔在 AI 获胜时捧腹笑，溪獭在 AI 失败时落泪。待机、思考、悔棋、平局和特殊终局也使用同一组角色。图形与动作由 `src/ui/MascotPortrait.cpp` 的 QPainter 绘制，随项目软件分发。 |
| `gomoku-original` | 8 个原创无语音提示音，由 `scripts/make-mascot-cues.py` 合成 | `laugh-rise`、`laugh-skip`、`laugh-fanfare` 用于胜利，`tear-fall`、`tear-drip`、`tear-sigh` 用于失败，`undo-tap` 与 `draw-pair` 分别用于悔棋和平局。产物为单声道 24 kHz、16 位 PCM WAV，随项目软件分发。 |

软件内的「AI 获胜」「玩家获胜」「悔棋成功」等是棋局状态文字。当前素材记录中的 `subtitle` 均为空。复现音效可在仓库根目录运行 `python scripts/make-mascot-cues.py`。

## 待授权候选

已核对公开网页。项目尚缺原版奶龙、奶娃的形象、台词及原声用于裁剪、改编和随桌面游戏及源码分发的明确许可。以下媒体均只登记来源，未下载。角色形象、剪辑和音轨的授权需分别核对。

| 来源 ID | 发布者或来源 | 候选用途与核对结果 | 链接 |
| --- | --- | --- | --- |
| `nailoong-official` | 第七印象文化传媒（深圳）有限公司 | 官方奶龙形象及授权渠道。官网介绍品牌及游戏授权业务，公开页面未提供本项目可用的分发许可。 | [官网](https://www.nailoong.com/) · [官方贴纸目录](https://linktr.ee/nailoong) |
| `nailoong-license-example` | 广州骏霖文化科技有限公司 | 可核实的第三方奶龙许可案例，授权对象和产品范围均为特定项目，授权内容排除转授权。 | [被授权方公示](https://www.junlinwh.com/ip-licenses/) |
| `nailoong-cry-iqiyi` | 爱奇艺《奶龙·欢乐表情包》 | 第 2 集含委屈大哭场景，时长 12 秒。页面提供在线观看，剪辑、台词、原声及离线再分发许可均待核实。 | [大哭候选](https://www.iqiyi.com/v_1pr6eelhlqo.html) |
| `nailoong-sad-youtube` | Nailoong official | 官方短片，供核对原版角色和情绪表现。未查到可随游戏发行的许可。 | [官方短片](https://www.youtube.com/watch?v=DQKNLoowWmQ) |
| `naiwa-laugh-douyin` | 暮玖拾壹 | 关联奶娃捧腹大笑的用户短片。原作品、实际台词、音轨及改编分发许可尚待核实。 | [抖音候选](https://www.douyin.com/video/7715106898782338523) |
| `naiwa-laugh-gif` | MemeCub | GIF 目录中可见捂肚或趴地大笑的候选。原作者与本项目发行许可尚待核实。 | [GIF 目录](https://memecub.com/zh/guides/%E5%A5%B6%E5%A8%83%E5%8A%A8%E5%9B%BE%E8%A1%A8%E6%83%85%E5%8C%85) |
| `naiwa-laugh-audio` | 抖音用户「开拓者 星 [圣诞限定]」 | 页面以笑声原声为题。录音权利人、表演者、与指定动画的对应关系及可分发许可尚待核实。 | [笑声候选](https://www.douyin.com/video/7609194675211516763) |

可另行评估明确标为 CC0 的通用替代音效，包括 Kenney 的界面音和游戏提示音，以及作者自录的无台词笑声、哭声。当前随包音效均由本项目合成。 [Kenney Interface Sounds](https://kenney.nl/assets/interface-sounds) · [Kenney Digital Audio](https://kenney.nl/assets/digital-audio) · [jburunet 笑声](https://freesound.org/people/jburunet/sounds/460923/) · [mvVoiceActing 哭声](https://freesound.org/people/mvVoiceActing/sounds/218184/) · [CC0 1.0](https://creativecommons.org/publicdomain/zero/1.0/)

## 维护资源清单

- `manifest.json` 的 `clips` 记录 `id`、`state`、`role`、`image`、`subtitle`、`audio`、`durationMs`、`source`、`license` 与 `redistributable`。`id` 唯一，`source` 对应本说明里的来源 ID。需要调侃开关控制的条目标记 `teasing: true`。
- 现有状态槽位为 `idle`、`newGame`、`thinking`、`win`、`lose`、`draw`、`undo`、`hardLoss`、`winStreak`、`loseStreak`。`win` 以 AI 获胜为准，`lose` 以 AI 失败为准，和 AI 执子颜色无关。
- 取得许可后，在本说明补充确切链接、权利人、许可范围、原版字幕及加工记录。把准许发行的媒体放入 `resources/mascot/`，在清单填入相对文件路径并将文件加入 `resources/gomoku.qrc`。`redistributable: true` 应有对应的分发许可，字幕应与已核实的原声对应。
- 用于本地音效播放的文件采用 16 位 PCM WAV。缺少图像时使用程序绘制角色，缺少音轨时继续展示视觉反馈。素材路径由 Qt 资源系统离线读取。

## 个人预览素材

可在单独的本地预览程序旁放置 `mascot-local/manifest.json` 和对应媒体。个人条目使用同一字段格式，并标记 `"personalOnly": true`、`"redistributable": false`。个人目录提供有效媒体时，优先选用对应状态的本地素材。正式打包仍从仓库的 Qt 资源清单构建发布包。

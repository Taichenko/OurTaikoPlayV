# 界面文字的译文

界面支持 English、日本語、简体中文。源码里直接写简体中文，用 `tr("返回")` 包起来；这里的 CSV 按中文原文给出英文和日文。用法见 `port/app/src/lang.h`。

## 改一条译文

1. 在 CSV 里改 `en` 或 `ja`。
2. 运行 `python3 port/tools/strings.py`，它会重新生成 `port/app/src/lang_table.h`（一起提交），并检查。

## 加一条文字

1. 源码里写 `tr("新文字")`；静态表里用 `N_("新文字")` 标记，显示时再 `tr()`。
2. 运行 `python3 port/tools/strings.py --missing`，把输出的行放进合适的 CSV。原版 OurTaikoPlay 有同样文字时会自动带上它的译文。
3. 补齐译文，再运行一次 `python3 port/tools/strings.py`。

同一句中文在不同地方要译得不同时，用 `TRC("上下文", "返回")`，并填写 `context` 列。

## 列

| 列 | 内容 |
| --- | --- |
| `context` | 只有 `TRC` / `NC_` 用到 |
| `zh` | 源码里的中文，原样 |
| `en`、`ja` | 译文；`%d`、`%s` 的种类和顺序必须与中文一致 |
| `upstream` | 对应原版的 `表/键`；填了就必须与原版译文完全相同 |
| `comment` | 说明；英文里需要保留汉字或假名时写 `lang: keep` |

`port/scripts/test.sh` 会运行同样的检查：漏标、漏译、多余的行、占位符不一致、字体缺字都会报错。

看效果：`OTPV_LANG=en port/scripts/preview.sh build/en`（或 `ja`）。

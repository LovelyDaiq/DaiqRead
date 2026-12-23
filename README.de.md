# DaiqRead

DaiqRead 是一个面向 Windows 的 C++ TXT 阅读器。项目不附带书籍或阅读密码。读者从本机选择 TXT 文件后即可阅读，书籍内容保存在读者自己的电脑上。

## 添加书本

1. 启动 DaiqRead。
2. 在书架页面点击“＋ 添加 TXT 书本”。
3. 在文件选择窗口中选择电脑上的 `.txt` 文件。
4. 选中的文件名会显示在书架上。点击书名即可打开。
5. 需要换书时，再点“＋ 添加 TXT 书本”，选择另一份 TXT。每次运行最多添加两本。

程序不会把所选 TXT 打包进 EXE 或上传到 GitHub。TXT 文件应使用 UTF-8、UTF-8 BOM 或 Windows 中文编码保存。

## 阅读操作

- 鼠标左键按住正文上下拖动，或使用触摸屏单指滑动。
- 使用鼠标滚轮上下滚动，按 PageUp / PageDown 翻页。
- 左侧章节目录和底部按钮可切换章节。
- 右上角设置可调整亮度、字体大小和白日／夜间模式。设置保存在当前 Windows 用户的注册表中。

## 构建

使用 Visual Studio 2022 或更新版本打开 `Read.vcxproj`，选择 Release / Win32 构建。或运行：

```bat
build.cmd
```

生成的独立 EXE 会放入 `release/DaiqRead.exe` 和 `F:\desktop\cs\DaiqRead.exe`。项目以 Windows 7 SP1、x86 为最低目标。

## 书籍与版权联系

本软件中的书本均为读者自行添加，与制作者无关。若有侵权，请联系 daiq@lovelydaiq.online。

# 反冲擂台 · Reflection Arena

一个 Windows 3D 机甲对战原型。使用 C++17、Win32/WGL 和 OpenGL 3.3 Core。场地、机甲、特效和 HUD 都由代码绘制。

[**下载 Windows x64 试玩版（ReflectionArena.exe）**](https://github.com/Vivianlee77/reflection-arena/releases/latest/download/ReflectionArena.exe)

下载后双击 EXE，按 `Enter` 开始对战。需要支持 OpenGL 3.3 Core 的显卡驱动。

![《反冲擂台》实机画面，橙色机甲撞上青色护栏后反弹](docs/gameplay.png)

## 从源码编译运行

编译需要 PATH 中有 MinGW-w64 的 `g++`，或在 MSVC Developer PowerShell 中使用 `cl`。在仓库根目录运行以下命令，启动后按 `Enter` 开始对战。

```powershell
.\build.ps1
.\build\ReflectionArena.exe
```

也可以用 CMake。游戏需要支持 OpenGL 3.3 Core 的 Windows 显卡驱动。

## 操作

| 键位 | 功能 |
| --- | --- |
| `Enter` | 开始或再打一局 |
| `WASD` 或方向键 | 移动。松开方向键会自动面向对手 |
| `J` | 轻击。按住方向键出招可以调整攻击方向 |
| `K` | 按住格挡。在对手预警弧变白时按下并保持到命中，可精准格挡并获得一格反冲蓄能 |
| `L` | 消耗蓄能打出反冲重击。把对手打向北侧青色护栏可反弹一次 |
| `R` | 重开 |
| `F1` | 显示角色碰撞半径和朝向 |
| `Esc` | 退出 |

开局可在对手接近时等待。看到橙色预警弧变白，按住 `K` 直到显示 `PERFECT GUARD`，然后朝对面青色护栏方向打 `L`。普通格挡可以挡住轻击，冲撞仍会造成少量伤害。

## 验证

```powershell
.\build\ReflectionArena.exe --self-test
.\build\ReflectionArena.exe --smoke-test --screenshot build\preview.bmp
```

`--self-test` 在无窗口模式验证移动、轻击、普通格挡、精准格挡、反冲命中和单次撞墙反弹。`--smoke-test` 另外创建隐藏的 WGL 窗口并提交一帧，可保存反弹场景预览。战斗逻辑以 60 Hz 固定步长更新，与图形绘制分离。

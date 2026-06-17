# PluginEditor.cpp UI 修改指南

这份文档帮助你快速看懂 `Source/PluginEditor.cpp` 里每块代码负责什么，重点是方便自己改界面。行号会随着代码改动变化，下面的范围按当前文件结构标注。

## 文件整体结构

`PluginEditor.cpp` 主要分成三层：

1. 全局 UI 常量和 LookAndFeel：颜色、字体、控件默认绘制风格。
2. `ResponseCurveComponent`：上方 EQ 曲线图、频谱、节点拖动、双击加 band。
3. `ContourEQAudioProcessorEditor`：整个插件窗口、控件创建、布局、参数绑定、模式切换。

如果只是改外观，通常只需要动第 1 层、第 2 层的 `paint()`，以及第 3 层的构造函数和 `resized()`。

## 顶部颜色和字体

位置：`PluginEditor.cpp` 顶部，约第 5 行开始。

这里定义了整套 UI 的基础颜色：

```cpp
const auto backgroundColour = juce::Colour (...);
const auto panelColour = juce::Colour (...);
const auto gridColour = juce::Colour (...);
const auto textColour = juce::Colour (...);
const auto accentColour = juce::Colour (...);
const auto curveColour = juce::Colour (...);
const auto inactiveColour = juce::Colour (...);
```

用途：

- `backgroundColour`：插件窗口主背景、输入框背景、部分标签底色。
- `panelColour`：曲线图面板和底部控制区面板。
- `gridColour`：曲线图网格线、输入框/下拉框边框。
- `textColour`：大部分文字颜色。
- `accentColour`：强调色，例如 0 dB 线、下拉框箭头、焦点边框。
- `curveColour`：主 EQ 响应曲线颜色。
- `inactiveColour`：禁用 band 节点颜色。

想整体换主题，优先改这里。

字体 helper：

```cpp
juce::Font serifFont (float height, int styleFlags = juce::Font::plain)
```

它统一返回默认衬线体。想换回无衬线，或指定字体名，可以从这里改。

## SerifLookAndFeel

位置：约第 41 行。

`SerifLookAndFeel` 负责那些不是直接 `Label::setFont()` 控制的控件文字，比如：

- `ComboBox`
- `PopupMenu`
- `ToggleButton`
- `TextButton`
- 默认 Label 字体

里面几个函数的作用：

- `SerifLookAndFeel()`：设置下拉菜单弹出层的背景、文字、高亮颜色。
- `getTextButtonFont()`：按钮文字字体。
- `getComboBoxFont()`：下拉框显示文字字体。
- `getLabelFont()`：默认 label 字体。
- `getPopupMenuFont()`：下拉菜单弹出项字体。
- `drawToggleButton()`：复选/开关按钮的绘制。这里保留 JUCE 默认 tick box，只把文字改成衬线体。

如果你发现某个控件字体没变，优先检查这里。

## ContinuousRotarySlider

位置：约第 103 行到第 245 行。

这是自定义旋钮滑块，核心目的是让旋钮拖动更顺手。

主要职责：

- 构造函数：设置旋钮样式和下方数值框。
- `mouseDown()` / `mouseDrag()` / `mouseUp()`：处理旋钮拖动和数值框上下拖动。
- `updateFromAngle()`：旋钮绕圈拖动时把角度变化转换成参数值。
- `updateFromTextDrag()`：拖数值框时把垂直距离转换成参数值。

通常不建议为了改 UI 改这里，除非你想改旋钮交互方式。旋钮颜色在 editor 构造函数里设置，不在这里。

## ResponseCurveComponent

位置：约第 248 行到第 1000 行。

这是上方最大的 EQ 图组件，负责画曲线、频谱、网格、band 节点，也负责鼠标拖动节点。

### ResponseCurveComponent::paint()

位置：约第 257 行。

这是曲线图最重要的 UI 绘制函数。

绘制顺序大致是：

1. 填充曲线图面板背景。
2. 绘制左侧 dB 标尺文字。
3. 裁剪到 plot 区域。
4. 绘制频率竖线网格。
5. 绘制增益横线网格，0 dB 线用 `accentColour`。
6. 绘制实时频谱填充和线条。
7. 绘制动态 EQ gain reduction 的玻璃感覆盖层。
8. 绘制底部频率标签。
9. 绘制主 EQ 响应曲线。
10. 绘制每个 band 的节点圆点。

常见修改点：

- 曲线图背景：`g.setColour (panelColour);`
- dB 标签字体大小：`g.setFont (serifFont (11.0f));`
- 频率标签字体大小：`g.setFont (serifFont (12.0f));`
- 主 EQ 曲线颜色：顶部的 `curveColour`
- 主 EQ 曲线粗细：

```cpp
g.strokePath (response, juce::PathStrokeType (...));
```

- band 节点大小：搜索 `juce::Rectangle<float> (14.0f, 14.0f)`
- 选中节点边框粗细：搜索 `isSelected ? 3.0f : 1.5f`

### 曲线数据生成

位置：约第 506 行。

- `createResponsePath()`：根据当前 EQ 参数生成主响应曲线路径。
- `createSpectrumPath()`：根据音频分析数据生成实时频谱路径。
- `createGainReductionPath()`：根据动态 EQ 压缩量生成 gain reduction 路径。

这些函数偏数据/算法。只改外观时，通常不要动这里。

### 曲线图布局和坐标转换

位置：约第 501 行、第 742 行到第 763 行。

- `getPlotBounds()`：决定曲线图内部真正绘图区域。左边留了 dB 标签空间。
- `xToFrequency()` / `frequencyToX()`：频率和 X 坐标互转。
- `yToGain()` / `gainToY()`：增益和 Y 坐标互转。

想给曲线图增加边距，改 `getPlotBounds()`。

### 鼠标交互

位置：约第 348 行到第 439 行。

- `mouseDown()`：点中 band 节点时开始拖动。
- `mouseDrag()`：拖动节点时更新频率、增益或 Q。
- `mouseUp()`：结束参数 gesture。
- `mouseDoubleClick()`：在空白区域双击新增 band。

如果只改视觉，不建议动这些。

## ContourEQAudioProcessorEditor 构造函数

位置：约第 1007 行。

这是整个插件窗口初始化的核心。大多数控件的文字、颜色、字体、参数绑定入口都在这里。

主要做了这些事：

1. 创建并启用 `SerifLookAndFeel`。
2. 开启 analyzer。
3. 设置窗口大小：`setSize (920, 760);`
4. 设置标题、副标题、各种 Label 文案和字体。
5. 给 ComboBox 填充选项。
6. 设置 RGB 输入框。
7. `addAndMakeVisible()` 把控件加入界面。
8. 给滑块、按钮、下拉框设置颜色。
9. 创建参数 attachment，把 UI 控件和 APVTS 参数绑定起来。
10. 设置回调，比如 band 选择变化、模式切换。

常见修改点：

- 改标题文字：`titleLabel.setText (...)`
- 改副标题文字：`subtitleLabel.setText (...)`
- 改窗口尺寸：`setSize (920, 760);`
- 改 label 字体大小：搜索 `setFont (serifFont (...))`
- 改滑块数值框颜色：搜索 `Slider::textBox...ColourId`
- 改下拉框颜色：搜索 `ComboBox::...ColourId`
- 改按钮文字颜色：搜索 `ToggleButton::textColourId`

注意：参数 attachment 这几行不要随便删：

```cpp
enabledAttachment = ...
typeAttachment = ...
frequencyAttachment = ...
```

它们负责把控件连接到插件参数。删掉后控件可能不再控制声音。

## Editor::paint()

位置：约第 1205 行。

这是整个插件窗口背景和底部控制区面板的绘制。

当前职责：

- `g.fillAll (backgroundColour);` 填充整个窗口背景。
- 计算底部控制区范围。
- 用 `panelColour` 画底部圆角面板。

常见修改点：

- 整体背景：顶部 `backgroundColour`
- 底部控制区背景：顶部 `panelColour`
- 底部面板圆角：`fillRoundedRectangle (..., 18.0f)`
- 底部面板高度：`removeFromBottom (315)`

如果想加渐变、纹理或边框，这里是入口。

## Editor::resized()

位置：约第 1214 行。

这是插件界面的布局函数。JUCE 里控件位置基本都在 `resized()` 里设置。

主要布局区域：

- 外边距：`getLocalBounds().reduced (20)`
- 顶部 header：标题、模式按钮、频谱 RGB 控制。
- 主曲线图：`responseCurve.setBounds (bounds);`
- 底部控制区：band 选择、type、enabled、三个主旋钮、动态 EQ 控件。

常见修改点：

- 整体边距：`reduced (20)`
- 顶部高度：`removeFromTop (56)`
- 曲线图和底部控制区比例：`removeFromBottom (305)`
- 左侧 band 控制宽度：`removeFromLeft (180)`
- 三个主旋钮宽度：`staticControls.getWidth() / 3`
- 动态 EQ 四个控件宽度：`controlsArea.getWidth() / 4`

想移动控件、调整间距、换布局，主要改这里。

## 控件变化和参数绑定

这些函数负责 UI 和参数状态同步，改外观时一般少动。

- `comboBoxChanged()`：处理 band/type/precision/mid-side 下拉框变化。
- `setSelectedBand()`：切换当前编辑的 band，并重新绑定对应参数。
- `refreshBandList()`：刷新 band 下拉列表。
- `updateControlLabels()`：根据当前 band 更新颜色、控件启用状态、动态 EQ 可用状态。
- `timerCallback()`：定时刷新 gain reduction 数值。
- `updateModeControls()`：Stereo 和 M/S 模式切换时刷新 UI。
- `updateSpectrumColour()`：读取 RGB 输入框，修改频谱颜色。
- `styleAnalyzerEditor()`：统一设置 RGB 输入框样式。

## PluginEditor.h 里对应的控件

`PluginEditor.h` 里声明了所有 UI 组件。想知道某个控件变量从哪里来的，去这里找。

常见变量：

- `responseCurve`：上方 EQ 图。
- `titleLabel` / `subtitleLabel`：标题和副标题。
- `selectedBandBox` / `typeBox` / `ratioBox` / `precisionBox`：下拉框。
- `enabledButton` / `dynamicButton` / `midSideModeButton`：开关按钮。
- `frequencySlider` / `gainSlider` / `qSlider`：主旋钮。
- `thresholdSlider` / `attackSlider` / `releaseSlider`：动态 EQ 旋钮。
- `redEditor` / `greenEditor` / `blueEditor`：频谱颜色 RGB 输入框。
- `serifLookAndFeel`：当前自定义衬线字体外观。

## 改 UI 时的推荐顺序

1. 先改顶部颜色常量，确认整体调性。
2. 再改 `ResponseCurveComponent::paint()`，处理曲线图和节点。
3. 再改 `ContourEQAudioProcessorEditor::paint()`，处理窗口背景和底部面板。
4. 最后改 `resized()`，调整控件位置和间距。
5. 每次改完跑一次构建：

```sh
cmake --build Builds/CMake/build/release
```

## 谨慎修改的地方

这些地方会影响功能或自动化参数，不建议只为了 UI 改：

- `createResponsePath()`：主 EQ 曲线计算。
- `mouseDrag()` / `mouseDown()` / `mouseUp()`：节点拖动和参数 gesture。
- `setSelectedBand()` 里的 attachment 创建。
- `timerCallback()` 里和参数 revision、gain reduction 相关的逻辑。
- `processAnalyzerSamples()` / `generateSpectrum()`：实时频谱分析。

如果只是改颜色、字体、大小、布局，基本不需要碰这些。

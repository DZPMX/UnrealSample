# RDR2 天气体积云原型（22 种天气）

云的形状、覆盖、风、22 种天气、光照公式、空气的浓度和颜色、最后一步调色都取自原作，天空由 UE 的天空大气按原作的空气参数画。只用 UE 材质和一个 C++ 天气控制器，引擎着色器没有改。颜色按 2026-12-21 在游戏里截的三帧标定，见“核对结果”。打开 `/RDR2VolumetricClouds/L_RDR2Cloud_Weather`（内容浏览器里要勾上“显示插件内容”），起点是原作那一帧的相机位置和朝向（原作水平视角 80.1°）。

这些都在插件 `Plugins/RDR2VolumetricClouds` 里，不引用项目 `/Game` 的内容：

| 目录 | 内容 |
|---|---|
| `Content` | 关卡、控制器蓝图、参数集合、材质、预设、贴图、地面。`Content/Ground` 是 L_WindTrace 的 `M_ValleyLoam` 和它的 12 张贴图的副本（2026-12-22 复制，约 100 MB），以后改 WindTrace 不会跟着变 |
| `Source/RDR2Weather` | C++ 天气控制器，模块名仍是 RDR2Weather |
| `Scripts` | 生成和核对脚本，下面提到的脚本都在这里 |

插件外面还留着：脚本生成的中间文件和研究、截帧资料在项目的 `tmp`，建材质脚本借用的 `SourceArt/HPCloudA0/DualLayer/material_graph.py`。2026-12-22 之前的旧位置是 `/Game/Prototype/RDR2Cloud`、`SourceArt/RDR2Cloud` 和插件 `RDR2Weather`，`tmp` 里以前的试验脚本和报告仍写着旧路径。

在搬之前就开过这个关卡的电脑上，编辑器加载云材质时会报一条找不到 `/Game/Prototype/RDR2Cloud/MPC_RDR2Weather` 的警告。这是本机派生数据缓存里的旧记录，资产里没有旧路径；引擎发现后会重新翻译材质，画面不受影响。

## 用法

关卡里的"天气控制器"（`BP_RDR2WeatherController`）负责全部天气逻辑。选中它，在细节面板的"天气"分组里改：

| 属性 | 作用 |
|---|---|
| 天气权重 | 22 个天气预设各一个权重，默认 SUNNY 是 1，其余是 0。给哪个填 1，就按过渡时长从当前天气变过去，其余自动归 0。 |
| 时刻 | 0 到 24 小时。预设的每个参数都随时刻变化，太阳也跟着转。时刻不会自己走。 |
| 过渡时长 | 换天气用多少秒，0 是立刻换。 |
| 太阳 | 随时刻转动的太阳（关卡里的“太阳”），控制器也设它的强度。不填就不转，云的光照也不更新。 |
| 天空大气 | 随天气变化的天空大气（关卡里的“天空大气”）：空气和霾的浓度、颜色、臭氧，以及空气看起来有多厚。不填就不改它，云照样按天气的空气受光。 |
| 大气层外阳光 | 大气层外的阳光照度，默认 10。太阳的强度是它乘天气在这个时刻的倍率，夜里是 0。调色按 10 对应原作的 100000 勒克斯标定，改了整体明暗会变。 |
| 低空薄雾 | 原作在云下面加的一层低空薄雾，默认开。关掉后阵雨的暗部会偏暗、偏冷，离截帧的颜色更远。 |

权重的规则：

- 同一时刻最多两种天气：当前的和正在变成的，和原作一样。过渡中两种天气的权重显示进度，例如 SUNNY 0.7、RAIN 0.3。
- 过渡中又给另一个天气填 1，它保持 1 等着，当前过渡走完再变过去。等着的期间再填别的，以最后填的为准。
- 只认 1。填别的数会被改回当前显示的值。
- 开始运行时，从权重最大的那个天气开始，不过渡。

编辑器里不点运行也实时：换天气的过渡、风吹云、转太阳都每帧在走，前提是视口开着实时刷新（默认开）。编辑器窗口不在前台时，引擎按"编辑器偏好设置 → 性能 → 后台时占用更少 CPU"会停掉实时刷新，云也就停了，回到前台继续。

运行中从别的蓝图换天气：拿到控制器，把"天气权重"里那个预设设成 1（Map 的 Add 节点会覆盖已有的值）。

改天气的样子：双击预设，在曲线表编辑器里改曲线；新天气就复制一份再改，然后加进控制器蓝图的"天气权重"。每一行是一个参数，横轴是时刻。行名必须和 `MPC_RDR2Weather` 的标量参数一一对应，另外有一行 ProfileRow，指定用高度剖面贴图的第几行。

## 结构

```
天气预设（曲线表，22 份）
   │  每帧读当前和目标两份 × 时刻，按过渡进度混合
BP_RDR2WeatherController（C++ 类 ARDR2WeatherController，模块 RDR2Weather）
   │  累加风带走的位移；按 C_RDR2SunOrbit 转动太阳；把天气的空气给天空大气；算出云受到的光；按太阳和视点画云影图
   │  写入
MPC_RDR2Weather（80 个标量 + 16 个向量）
   │  读                         覆盖图 → 云影光线 → 云影图（三张渲染目标，控制器每帧依次画）
   │                                                    │ 读
M_RDR2Weather_Clouds（体积云）   M_RDR2Weather_HighClouds（天空穹顶上的卷云和高空薄幕）
M_RDR2Weather_ColorGrade（原作最后一步调色，代替 UE 的色调映射）   M_RDR2Weather_GroundShadow（太阳的光照函数，把云影投到地面）
```

材质只按参数画云，不知道有哪些天气、现在几点、风往哪吹。参数集合的默认值是原作那一帧（CLOUDS，约 7 点 42 分），关卡里没有控制器时也能看到云。

控制器的规则在 `Source/RDR2Weather/Private/RDR2WeatherController.cpp`；蓝图子类只填数据：22 份预设和默认权重、参数集合、太阳轨道曲线和倾角。每帧做这几件事：

- **接收新填的 1。** 和上一帧控制器自己写出的权重比，哪个预设新变成 1，就是要换的天气。
- **过渡。** 两份预设的每个参数按进度线性混合，高度剖面是两条完整剖面混合，和原作一致。
- **风。** 每帧按当前混合后的风速、风向累加位移，所以过渡中风也平滑变化，云不会跳。风向按度数直接线性混合：原作记录的那一帧这样算误差 0.00001°，按向量混合误差 0.005°。跨过 0° 的过渡会绕大半圈，原作是否也这样没有核实。卷云按原作只往东走。
- **显示权重。** 把当前的混合写回"天气权重"。
- **写参数。** 预设参数原样写入参数集合，另写高度剖面的行号和进度、四种位移、来风方向。
- **转太阳。** 按时刻从 `C_RDR2SunOrbit` 读出太阳在轨道上的角度，转动 Sun 指向的平行光。云和天空都跟着这盏灯的方向算光照。
- **算光照。** 太阳强度 = 大气层外阳光 × 天气的倍率；按天气的空气设天空大气；在 CPU 上算出阳光穿过空气剩多少、天空有多亮，写成五个颜色给材质读。见“光照”的光源。
- **画云影图。** 按太阳方向和上一帧登记的第一个透视视点算出云影图的位置和朝向，写进参数集合，再依次画三张渲染目标：覆盖图、云影光线、过滤后的云影图。没有渲染过的视图（例如命令行编辑器）时不画。见“光照”的云影。

几点说明：

- 细节面板里改任何属性，控制器当场重算一次（构造时调用），不用等下一帧。
- 关掉控制器的 Tick 时，可以从蓝图调用 Advance Weather 手动推进一帧，核对脚本就是这样一步步走的。
- 曝光、暗角和调色由关卡里的“原作调色”（全局后处理体积）完成，见“调色”。阳光强度和天空的空气随天气变，用的是原作自己的数值，不是为了压暗另外调的。

## 光照

光照公式是原作的，写在材质里；光源的颜色由控制器按原作的空气参数算好。天空的颜色由 UE 的天空大气用同一份空气画出来。

### 云材质

- **输出**：Base Color（反照率）接 0，引擎因此不再给云打自己的光；Subsurface Color（衰减）接云、雨幕和低空薄雾的总密度；Emissive 接总密度 × 看到的光（光照透过空气剩下的部分，加上空气自己的光）。UE 的云通道只负责步进和积分，每一步加上 (S − S·e^(−密度 × 步长)) ÷ 密度 × 透过率，和原作同一个积分式。
- **雨幕和低空薄雾**：雨幕挂在第二层云下面，从地面到云底往上 130 米。薄雾的密度 = (1 − sat((高度 − HazeHeight) ÷ HazeFalloff))³ × HazeDensity。两者都乘 RainScale（原作共用 `localized_fog_density_mult_raymarch`）。只有雨幕或薄雾、没有云的点，下面都叫“只有雨幕的点”。阵雨云暗部的亮度和暖色主要来自薄雾，曾经按要求去掉，对过截帧后按原作加回，可以在控制器上关。
- **光照** = (阳光 × 相位 × 阳光可见度 × 云影 + 补光 × 阳光可见度 + 天空光 × 天空可见度 × (视线 z × 0.5 + 1) × 2/3) × 高度可见度。只有雨幕没有云的点，补光也乘云影。研究资料 05 第 3、5 节。
  - 阳光可见度（`MF_RDR2Weather_LightVisibility`）：受光方向从正上方往太阳偏 SunDirectionWeight，在 0.25、0.5、1、2、4 倍 LightStepLength 处各采一点，大轮廓密度加侵蚀后密度，按权重 0.1、0.2、0.4、0.8、1.6 乘 SunExtinction 指数衰减；再乘薄处变暗 1 − e^(−近点密度 × ThinDarkening)。
  - 天空可见度：1 倍处的近点和正上方 100 米的点，按 SkyExtinction 指数衰减。
  - 相位：两瓣。宽瓣的 g 是 PhaseForward 的 2/3，乘 WideLobeGain，稀薄处按 WideLobeThinGain 变弱；窄瓣有随密度升高的下限 BackLightFloor。
  - 只有雨幕没有云的点，阳光和天空光都按 e^(−密度 × RainLightExtinction)。
  - 高度可见度（原作的 V高）= (1 − √sat(1 − (高度 − HeightShadowBase) ÷ HeightShadowFalloff) × HeightShadowAmount)²，高度是采样点的游戏高度（平面，米），和相机无关。低于基准高度最暗，往上 HeightShadowFalloff 米后不再压暗；远处的云因为云层弯曲，平面高度低，也会被压暗。原作写成相对相机的高度 × M[3].x + M[3].y；原作记录那一帧 M[3] = (−1/700, 0.91278)，正好是那一刻的 `fog_shadow_falloff` 700、`fog_shadow_base_height` 0 和相机高度 61.06 米。强度用的是 `local_atmosphere_fog_shadow_amount`（C63.z），不是同名不带前缀的 `fog_shadow_amount`。原作的天空光乘 sat(高度可见度 × `fog_shadow_ambient_mult`)，这个倍率 22 种天气全天都是 1。原作的阳光、补光还要乘地形可见度，这里没有游戏的地形，没有做。
  - 云影（原作的 Vmap，研究资料 03 第 529–707 行、07 的 S10、05 第 47–50 行）：一张垂直阳光的图，边长 10 公里，每个纹素记录沿阳光的一个代表深度（指数编码），云里的点拿自己的深度和它比，得出阳光被上方云层挡掉多少。
    - 投影：从视点正下方高度 0 的点逆着阳光走到云顶球面（球心在它下方 318 公里），交点是图心，所以图心在视点向阳一侧的云顶上；交点超过 32 公里时图心取 32 公里处。横轴、纵轴垂直于阳光，深度沿阳光量，单位米。
    - 云影光线（`M_RDR2Weather_ShadowRays`，每个纹素一条）：从图面上的点顺着阳光走，进入云顶球面后先倒退 37.5 米 × 抖动（原作蓝噪声第 0 层在纹素 & 63 处的值取小数部分）；走到云底球面，没碰到云底就走到离开云顶球面，向下的光再以高度 −57 米为止，最远 32 公里。步数 N = max(取整(长度 ÷ 150), 2)，每步长度 ÷ N，透过率低于 0.001 时停下。没碰到云顶球面的纹素记 0，倒退后已在地面以下的记 e^(g × 入云距离)。每步的密度是没有侵蚀、没有切变的大轮廓密度（宽形状 × 大尺度噪声，按 0.15 到 ErosionTopLow 重映射），覆盖从覆盖图读。记录 S = e^(g × (d + T × (F − d)))，g = CloudShadowExponent ÷ 318000，T 是剩下的透过率，F 是走到地面的深度；d 是入云距离加一个代表深度 Z：Z 从 F 开始，每走一步按剩余透过率的四次方往这一步的位置挪，不是简单的加权平均。
    - 过滤（`M_RDR2Weather_ShadowFilter`）：5 × 5 格平均。纵向超出图边时取边上那一行（原作纵向用钳制采样），横向超出的按 0（原作横向按整数读取）。
    - 查图（`MF_RDR2Weather_CloudShadow`，在切变后的位置）：u = sat(S ÷ e^(g × 点的深度))，加深成 sat((1 + CloudShadowDarkening) × u − CloudShadowDarkening)；离图边 10% 以内（每边 500 米）渐变到 CloudShadowBase，图外就是它；云影 = max(结果², 1 − CloudShadowStrength)。原作的下限是 1 − CloudShadowStrength × l，l 是从两个没认出来的全局量里取的光源权重（研究资料 02 的 C64），原作记录的两帧都是 1；这里按 1，和受光方向偏置 SunDirectionWeight 里同一个 l 的处理一致。
    - 在云里还是只有雨幕，按云的密度是否大于 0 判断，和原作一样。
    - 乘到哪：云里的点只乘阳光 × 相位一项；只有雨幕的点阳光和补光都乘；天空光不乘。
- **光源**（控制器的 LightClouds 和 `RDR2AirLight.cpp`，每帧在 CPU 上算，写进参数集合的五个向量）：
  - 空气：散射系数是截帧里读出的基准值乘除天气的倍率，三帧最大差 0.05%。空气的散射还按每种天气自己的红绿蓝波长（GasWavelength）变：和波长的四次方成反比，基准是 680、550、440 纳米。空气（GasDivisor、GasTint）按 8 千米标高变稀，霾（ParticleDensity × (1 + ParticleGain)）按 ParticleHeight 变稀，霾的吸收是散射的 1/9，臭氧和空气一起变稀。
  - 阳光（CloudSunLight）：大气层外阳光穿过这份空气到 1500 米剩下的比例 T，除以 π 后拆成颜色（长度为 1 的向量）和强度，按天气各保留一部分（SunTintKept、SunDimmingKept），乘 SunColor、SunStrength。高空云（CirrusSunLight）取 8000 米，颜色全部保留，强度按 CirrusDimming。太阳落到某个高度的地平线以下之前，在最后一个太阳直径（0.5357°，约两分钟）里平滑减弱到 0，天气保留的那部分也一样：原作夜里照云的是月亮，这里没有，所以太阳落山后云上没有阳光。
  - 天空光（CloudSkyLight）：上半球 64 个方向各算一次天空亮度，按原作的六面环境立方汇总平均，乘 SkyColor、SkyStrength，除以 π × SkyDarkening。
  - 补光（CloudSunFill）：天顶附近 7 个方向的天空亮度之和 ÷ 12，乘 SkyColor、SkyStrength、SunColor、FillStrength。
  - 多次散射没有照原作的查找表做，用均匀的 0.1 份代替，是对三帧拟合的数。
- **镜头和云之间的空气**：云暗部的亮度大部分来自这里。每个采样点用 UE 的 SkyAtmosphereAerialPerspective 节点取这段空气，自己的光乘 `MF_RDR2Weather_LitAir`：从相机到采样点均匀取 4 点，云影 × 高度可见度取平均；照不到的部分保留 AirInShadow（天空光的颜色 × AirKeptInShadow）。UE 云通道自带的空气透视在这个体积云组件上关掉了，因为它算云距离时会被前面极薄的雨幕拉近，画面上出现一道弧线。
- **弯曲**：云层按原作的 318 公里半径弯曲，球心跟着相机，在材质里算，和天空大气无关。

### 高空卷云和薄幕

画在天空穹顶上，引擎不给穹顶打光，所以和云一样在材质里算：阳光读 CirrusSunLight，天空光读 CloudSkyLight。最后面是 UE 的天空（SkyAtmosphereViewLuminance 加太阳圆盘），往前依次叠卷云和薄幕。

### 调色

`M_RDR2Weather_ColorGrade` 代替 UE 的色调映射，公式解自截帧的色调映射着色器，依次是：

1. 从上到下三段亮度倍率（GradeTop、GradeMiddle、GradeBottom），乘暗角（VignetteKept）。
2. 曝光，单位是 2 的幂：max(−1.15 × ln(亮度，尼特) + 6.9 − 10 + ExposureOffset, ExposureFloor)。常数来自 `visualsettings.dat` 的 `Exposure.curve`。这条曲线算两次再按 LocalExposure（10% 到 50%，随天气和时刻变）混合：一次用画面的平均亮度，一次用像素自己的亮度。
   - 平均亮度用 UE 自动曝光测到的值，只量画面中间一块（横向 35% 到 65%，纵向 27.5% 到 92.5%，由测光遮罩 `T_RDR2Weather_MeterMask` 划定），去掉最暗的 30% 和最亮的 20%，和原作一样。所以曝光和地面有多亮有关。
   - UE 测光的下限放到 EV −16，默认的 −10 会让日落后一刻钟就全黑。
   - 明亮的白天停在下限 ExposureFloor。
3. 胶片曲线（Hable，A 0.22、B 0.3、C 0.1、D 0.2、E 0.0033、F 0.3），转成显示编码（原作自己的：0.0031 以下乘 9.265，以上 1.04714 × x^(1/2.2) − 0.04714，不是 sRGB），0.95 以上压缩。原作的 E 随曝光略有变化，白天的曝光倍率（2 的幂）不到 0.001 时就是 0.0033，这里固定用它。
4. 16³ 调色表。原作有 9 张天气表，按气温和湿度选相邻四张混合；`T_RDR2Weather_LookTables` 把它们拼成一张。气温、湿度取原作的逐时气温、海拔修正和地区设置，按 80 米海拔算；地区优先用 `scarlettMeadows5`，没有就用 `westGrizzlies`，再没有用 `newaustin_west`。换地区色调会变，这里没有做成选项。

只作用于这个关卡。把“原作调色”删掉就回到 UE 自己的色调映射，画面会偏冷、暗部更黑。

### 关卡设置

| 对象 | 设置 | 原因 |
|---|---|---|
| 天空大气 | 地球半径 6360 公里，地面反照率 0，多次散射 0.357，臭氧从地面往上到 16 公里线性减到 0；其余由控制器按天气写 | 原作的大气也是 6360 公里（研究资料 11G），天空不受地面反光。原作的臭氧按 8 公里标高变稀，这里用总量相同的线性分布代替。0.357 只在一张截帧里读到，另用薄雾那一帧的天空查找表验证过：按它重算，和游戏的表相差约 1%。半径写在 `RDR2AirLight.cpp` 里，改关卡的半径要一起改。 |
| 太阳 | 强度由控制器写，Atmosphere Sun Light，不投云影；光照函数 `M_RDR2Weather_GroundShadow`，Fade Distance 40 公里 | 云材质的反照率是 0，引擎的云影贴图只会压暗大气和地面，还要另画一张。云投在云、雨幕和地面上的影子都来自控制器画的那张云影图：云在材质里读，地面由光照函数读，见“光照”。光照函数的距离盖住整块地面。 |
| 体积云 | Layer Bottom 0，Layer Height 1.5 公里 | 云层从地面算起，云顶 1500 米。 |
| | Tracing Max Distance 22 公里（从相机量），Start Distance 160 米 | 原作的远处范围；最近 160 米属于原作另一套近处体积，这里没有做。 |
| | View Sample Count Scale 8 | 到引擎上限 768 步；用 4 时云边能看出颗粒。 |
| | Stop Tracing Transmittance Threshold 0.05 | 原作在剩下 0.05 的光时停下。 |
| | Aerial Perspective 的 Rayleigh、Mie Start Distance 1000 公里 | 等于关掉 UE 自带的空气透视，空气由云材质自己加。引擎因此每个视图多生成两张 32 × 32 × 16 的空气透视体积。 |
| 天空穹顶 | 高空卷云和薄幕的材质 | 见上。 |
| 地面 | `SM_RDR2Weather_Ground`（起点周围 1.2 公里）和 `SM_RDR2Weather_GroundFar`（到 32 公里），材质是 `Ground/M_ValleyLoam`，L_WindTrace 那份的副本，只把贴图换成插件里的副本 | 见下。 |
| 天空光 | 可移动，实时采集 | 云影里的地面只有它照亮。云和天空穹顶不受它影响。 |
| 原作调色 | 全局后处理体积：调色材质；自动曝光用直方图，测光遮罩，补偿 0，取 30% 到 80%，最低亮度和直方图下限 EV −16 | 见“调色”。 |
| | 全局光照和反射都设为 None，关掉 Lumen | 空旷的地面用不上反弹光。Lumen 会留着白天的余光，日落后曝光升高，草地会在全黑的天空下发亮，还带一块块斑。要在这个关卡里摆房子之类的东西，可以在这里改回 Lumen。 |

地面是凑合用的，不是游戏的地图：给云一条地平线，给曝光一块可以量的地面。`make_terrain.py` 生成，要点：

- 播放时生成 Character3C 的小木人（工程的默认 GameMode，关卡不再覆盖它），从起点落到下方 1.3 米的草地上。用 `-game` 测耗时也会带上小木人；下面已有的耗时都没有它。
- 地形是连绵的草坡和山谷，高度 0 到 100 米，主要的山间距约 1 公里，跟着地球弯下去。起点仍在 64 米（相机 66.02 米，和第一张截帧同高），脚下接近水平，往前能看到山谷和最远约 5 公里的山。起点周围 1.2 公里内最陡 18 度，小木人都走得上去。
- 换起伏或换起点：改 `make_terrain.py` 里的 `HILLS`（波长、高度）、`TOP` 和 `PLACE`（起点落在哪一片）。`PLACE` 要重新挑，让起点正好是 64 米。生成后先删掉工程里两块旧网格，再跑 `import_assets.py`，它不会覆盖已有的资产。
- 看得远也就看得到 UE 的两个限制，见“已知问题”里的远处地面和亮斑。
- 分成两块，是因为 Nanite 按网格的宽度取整坐标：整块 64 公里宽时一格 4 厘米，低太阳时起点附近会出现一块块黑斑。近处单独一块，一格约 0.13 厘米。
- 地面盖住了下半屏的高空薄幕。原来那一片亮白会把曝光拉低，换成地面和原作的测光后，正午上半屏的显示亮度是原来的：THUNDER 2.2 倍，THUNDERSTORM 2.0 倍，HURRICANE 1.9 倍，RAIN、DRIZZLE、HAIL、SLEET 约 1.5 倍，SandStorm 1.15 倍，BLIZZARD 1.1 倍，其余天气变化不超过 5%。
- 草地的贴图重复看得出来，晴天最明显。

## 太阳轨道

太阳在一个大圆上走：圆经过正东和正西的地平线，圆面从正北倾斜 125°（`time.xml` 的 `sun_roll`，`sun_yaw` 为 0），所以太阳从东边升起，经南边天空落到西边，最高 55°。

在圆上走到哪里由 `visualsettings.dat` 的日出日落设置决定，单位是半圈，0.5 是东边地平线，1.5 是西边地平线：

| 时刻 | 角度（设置值） | 沿轨道，从东边地平线量起 |
|---|---|---|
| 6 时（日出开始） | 0.505 | 0.9° |
| 8 时（日出结束） | 0.605 | 18.9° |
| 18 时（日落开始） | 1.40 | 162° |
| 20 时（日落结束） | 1.5 | 180° |

关键点之间线性。太阳在 13 时最高，6 时前和 20 时后在地平线下。

`sun_orbit.py` 读这两个文件算出曲线，`make_textures.py` 把它写成 `C_RDR2SunOrbit.csv`（时刻 → 沿轨道的角度，度），导入成曲线资产，控制器读它。

`time.xml` 每个整点样本的名字里也带一个角度（如"12:00 = 1.57"），按它算 7.7 时太阳应在 6°，运行时记录是 16.2°，对不上，没有用。

限制：

- 20 时到次日 6 时这段原作没有给，这里按线性接上。没有夜里的运行时记录核对。
- 原作的日出日落设置不随日期变；有没有别处按日期改它，没有查到。
- 夜里太阳在地平线下，云和天空都是黑的。原作夜里有月亮（`moon_roll` −130）和星空，这里没有做。

## 重建顺序

1. 编译工程（模块 RDR2Weather）。
2. `make_textures.py`：普通 Python，从研究资料生成 22 份预设的 CSV、太阳轨道 CSV、调色表、测光遮罩和贴图，放到 `tmp/rdr2cloud_20261220`。`make_terrain.py`：用 Blender 运行（`blender.exe -b --factory-startup -P make_terrain.py`），生成两块地面的 FBX，放到同一处。
3. 以下脚本依次用命令行编辑器 `-run=pythonscript` 运行：
   - `import_assets.py`：导入预设、太阳轨道、贴图和地面（材质 `Ground/M_ValleyLoam` 要先在，脚本不生成它），建云影的三张渲染目标，已有的保留（编辑器里改过的预设不会被覆盖）。
   - `build_functions.py`：参数集合和材质函数。
   - `build_cloud_shadow.py`：控制器画云影图用的三个材质。
   - `build_ground_shadow.py`：太阳的光照函数，把云影投到地面。
   - `build_clouds.py`、`build_high_clouds.py`：两个材质和实例。
   - `build_color_grade.py`：调色材质。
   - `build_controller.py`：控制器蓝图，C++ 控制器的子类，只填数据。
   - `create_level.py`：测试关卡，太阳交给控制器。

除 `import_assets.py` 外，遇到已有资产会停下，需先删除。建材质借用了 `SourceArt/HPCloudA0/DualLayer/material_graph.py`。`weather_table.py` 是参数表的唯一来源：预设的行、参数集合的标量、材质读的名字都由它决定。

## 核对结果

| 检查 | 范围 | 结果 |
|---|---|---|
| `check_captures.py`：正式关卡对游戏截帧，同天气、时刻、机位和风，曝光和调色都走正式流程；上半屏缩小后逐像素比 | 三帧：MISTY 7.44 时，SHOWER 8.16、8.34 时。空气基准值、多次散射、天空光的拟合数用过这三帧，不是盲测 | 平均色差（满值 255）2.7、6.4、4.5（2026-12-22 换成起伏地形后；换之前是 2.7、6.0、4.4，SHOWER 8.16 时整体暗了约 1）；加地面和原作测光之前是 3.0、7.2、5.1，改颜色之前是 21.0、19.5、23.3；明暗相关度 0.994、0.990、0.993。其他天气和时刻没有截帧可比 |
| UE 渲染的天空（去掉云和地面）对原作天空算法（CPU 重算，用薄雾那一帧的查找表验证过）；脚本在 `tmp/rdr2cloud_review/sky_color/study` | 20 组天气和时刻，每组约 280 个方向，离太阳 8 度以内不算 | 加波长之前偏得最多的通道，前后的比值（1 是一致）：DRIZZLE 7.5 时蓝 0.61 → 0.89，SLEET 12 时绿 1.34 → 1.05，BLIZZARD 12 时蓝 0.73 → 0.92，SNOW 18.5 时蓝 0.37 → 0.71。使用基准波长的天气不变 |
| `check_reference.py`：参数表对运行中的游戏 | CLOUDS 两次、RAIN 一次运行时记录，共 150 个值（80 + 35 + 35；原作那一帧另有高度可见度强度和云影四项，高度可见度的基准高度和衰减距离没有记录） | 误差除以该参数全天曲线的最大绝对值，最大 0.0008（半精度存储）；记录没有时刻，取误差最小的时刻 |
| 预设里云影的四行对研究资料的原表（`Atmosphere.csv`，`update_1.rpf`，GLOBAL） | 22 种天气 × 4 行 × 14 个关键点，共 1232 个值（24 时一列是 0 时的复制） | 按半精度换算后全部相同 |
| 同上：CPU 公式对研究数据 | 覆盖 130 个值、密度 96 点、相位 344 步 | 误差最大 3e-5 |
| 同上：空气参数、光源颜色、气温和湿度对三张截帧的常量 | 空气 18 个值，光源 36 个值，气温湿度 6 个值 | 空气最大相对差 0.0004；光源平均差 2.9%，最大 7.6%；气温湿度换成调色表位置后最大差 0.06 |
| CPU 公式：日出日落时云受到的阳光，每 0.01 小时一步 | 22 种天气的云和高空云，5.5 到 6.1 时、19.9 到 20.5 时 | 平滑减弱；一步最大 0.23（OVERCAST 20.07 时，正午是 2.57），多数天气在 0.1 以内 |
| 同上：阳光和天空可见度 | 14 点 | 最大差 0.009，来自贴图量化 |
| 同上：风的位移对游戏自己的累计值 | 48 个分量 | 最大差 2 毫米 |
| 同上：太阳轨道对运行时记录 | 4 次记录，6.0、7.7、16.7、17.4 时。下午两次只记了受光步向量，从它的水平方向反推太阳 | 都在轨道面上（差 0.00001°）；沿轨道的角度最大差 0.045° |
| 同上：逐点算覆盖对原作的 512 格覆盖图 | 2000 点 | 第一层无差；第二层平均差 0.012，最大 0.13 |
| `check_gpu.py`：材质函数对 CPU 公式，参数直接写进参数集合 | 22 种天气，整点单天气 44 组、任意时刻两天气混合 60 组，含风位移；覆盖 1040 点，密度 1020 点，阳光和天空可见度 655 点 | 覆盖最大差 0.0014；密度平均差 0.0007，最大 0.012；阳光可见度平均差 0.0005，最大 0.043；天空可见度平均差 0.0004，最大 0.007 |
| 同上：高空云 | 22 种天气 × 15 个方向，都在地平线以上 | 卷云不透明度最大差 0.01，薄幕 2e-7 |
| 同上：云影图，按控制器的顺序画三张渲染目标，读回抽样的纹素；CPU 直接读原作的蓝噪声贴图 | 8 组天气和时刻，含 7.7、19.5 时（CLOUDS）的低太阳和晴转雨 50%；蓝噪声 4096 纹素，覆盖图 160 纹素，云影光线 160 纹素，过滤后 48 纹素，查图 96 个随机点（不一定在有云的地方） | 材质读到的蓝噪声对原作贴图最大差 9e-8（16 位一级是 1.5e-5）；覆盖图最大差 0.0009；光线和过滤后的深度（编码值取对数除以指数系数换回米）平均差 0.4、1.6 米，最大 24、11 米；查图得到的可见度平均差 0.0001，最大 0.005 |
| `check_controller.py`：控制器写出的值和显示的权重对 Python 规则（`check_rules.py`），一步步推进 | 新放进关卡；逐个切到 22 份预设 × 4 个时刻；随机长度的 2500 帧，完成 8 次过渡，其中 19 次在过渡中途填 1，1000 帧有天气在等 | 相对误差最大 3e-6、1e-4、8e-5；太阳方向差最大 0.00003° |
| `check_editor_tick.py`：编辑器里不点运行，控制器自己每帧走，对同一套规则逐帧重放 | 240 帧：第 20 帧给 RAIN 填 1，过渡中第 60 帧给 SNOW 填 1；视口先移到 1.4 公里外。无窗口编辑器不在前台，测试时临时关掉了后台节流；它有两个透视视口，只画活动的那个，测试驾驶一台相机来移动它 | 过渡进度、显示的权重最大差 3e-7，风的位移 2e-6 米；SNOW 等到 SUNNY→RAIN 走完才开始；参数集合里云影图的视点（CloudShadowView）从第 2 帧起对上视口，之后差 8e-5 厘米 |
| `check_rays.py`：控制器驱动的成品材质加真实云通道，对 CPU 整条射线 | 6 种天气或过渡 × 8 条射线，都带低空薄雾、高度可见度和云影。阳光、补光、天空光轮流设成 1、其余设成 0，按绝对值比；测试时隐藏天空穹顶和地面、关掉 UE 体积渲染目标，空气这一项由 `check_captures.py` 看。视口先放到射线起点，控制器为它画云影图；CPU 按控制器写出的视点算自己的云影图 | 控制器算的投影对 CPU：中心差 0.00006 米，轴 3e-8。透过率、天空光、阳光、补光最大差 0.021、0.021、0.012、0.031 |
| 正式关卡截图，加地面、云影、天空光和原作测光之后，1080p，画质 Epic | 22 种天气正午；SUNNY、CLOUDS、RAIN、THUNDERSTORM 的 0、6.5、9、18、19.5、21.5 时；黎明和黄昏 12 张 | 目检：地面的明暗跟着天气走，雨、雷暴时不再像晴天；雷暴、飓风的云看得清层次；日落后天和地一起暗下去，SUNNY 到 21 时、RAIN 到 20.5 时全黑。参数集合对参数表最大相对差 3.8e-6。雷暴、阵雨正午的地平线上有一条亮边，是云影外照到阳光的缓坡 |
| 地面的黑斑和夜里的亮斑，修复前后同机位 | 10 张对 10 张 | 近处的黑斑在修复前三次重拍都在同一处，拆成两块后没有了；关掉 Lumen 后 21.5 时地面全黑，阵雨、雷暴时地面上的斑驳也没有了 |
| 起伏地形（0 到 100 米）换进正式关卡之后，960×540 | 22 种天气正午，另有 SUNNY 18.3 时和山顶视角；播放时让小木人从起点朝两个方向各走约 100 米 | 目检：近处的草坡和云都正常；远山发白和山谷里的亮斑见“已知问题”。小木人全程没有离地，16 个位置上脚离脚本算出的地面都不到 3 厘米；18 度的最陡处没有走到，角色能走的上限是 44.8 度 |
| 正式关卡截图，改颜色之后，1080p，画质 Epic | 22 种天气正午；SUNNY、CLOUDS、RAIN、THUNDERSTORM 的 0、6.5、9、18、19.5、21.5 时；低空薄雾开和关；SUNNY→RAIN、CLOUDS→THUNDERSTORM 过渡 50%；CLOUDS、RAIN 日落后到 22 时共 12 张 | 目检：白天各天气的颜色说得通，雨天是灰的，不再发蓝；雷暴类偏暗，原因见“关卡设置”；夜里全黑。薄雾开关生效，关掉后写进参数集合的浓度是 0。SUNNY→RAIN 过渡一半时满屏是雾。以下几行是改颜色之前的结果 |
| 改颜色之前的正式关卡截图，参数：天气只经控制器切换 | 22 种天气正午和 19.5 时，另有 RAIN、THUNDERSTORM、THUNDER、HURRICANE、OVERCAST、晴转雨 30% 和 60%、RAIN 16.7 时共 14 个视角，都在起点；每张拍前让控制器按当前天气重画云影图 | 参数集合当时的 79 个标量对参数表最大相对差 2.6e-6；58 张的云影图都画在机位上 |
| 加高度可见度前后，同一机位，工程默认的自动曝光和画质设置，1080p | 同上 58 张 | 上半屏平均颜色每通道平均差（满值 255）：正午 THUNDER 约 40、THUNDERSTORM 约 25、RAIN 和 DRIZZLE 约 11；19.5 时 THUNDER 约 28、THUNDERSTORM 约 21、HAIL 约 15。CLOUDS、FOG、MISTY 和雪天正午不变。晴转雨 30%、60% 的雨幕墙几乎没变：墙铺满画面，自动曝光把它提回原来的亮度 |
| 加云影前后，同上 | 同上 58 张 | 同样的量：正午 DRIZZLE 约 37、SNOWLIGHT 约 25、HAIL 和 RAIN 约 15、SandStorm 约 23，19.5 时 THUNDERSTORM 约 30、RAIN 约 22、OVERCASTDARK 约 18；RAIN 机位约 20、RAIN 16.7 时约 25。HIGHPRESSURE、SUNNY、MISTY、FOG 正午和 19.5 时变化不超过 4.5。晴转雨 30% 朝雨幕看，云下的雨幕出现一道道影子；有几张平均反而更亮，推测是自动曝光把整屏变暗的画面提亮了，没有锁曝光对照 |
| 复核后的修改前后（抖动换成原作蓝噪声并取小数部分、云内判定改成密度大于 0），同上 | 同上 58 张 | 上半屏逐像素平均差 0.1 到 4.7（满值 255），平均亮度变化不超过 0.4；作为参照，运动测试里同一位置重拍一次差 1.4 到 2.2。差最大的三张（晴转雨 60% 背向、SHOWER 正午、THUNDERSTORM 19.5 时）并排看不出区别 |
| 对照旧版（材质内原作光照、318 公里大气，最后一次给你看的那版），同一机位，`r.VolumetricRenderTarget.Mode` 3，缩成 64×36 取上半屏 | 正午 12 种天气对旧版原图；22 种天气正午和 19.5 时对“旧版材质只换 6360 公里大气” | 对旧版原图每通道平均差 0.1 到 4.0（满值 255，FOG 最大），全部来自大气半径；对“只换大气”不超过 0.3 |
| 运动时的云影图：视点每步移 0.5 米（每秒 30 米、60 帧）重画一次。先在固定的世界位置查图，再看画面 | 查图：DRIZZLE 正午、THUNDERSTORM 19.5 时、CLOUDS 7.7 时，各 60 点 × 20 步，另有每步 5 米。画面：THUNDERSTORM 19.5 时背着和朝着太阳，各 6 到 10 步，和同一位置重拍一张比。高分辨率截图之后被画的视口不再跟着驾驶的相机，这组图由测试脚本按相机位置自己画云影图，公式和控制器相同 | 查图（复核后的修改之后重测）：每步的变化 95% 在 0.0008 以内，DRIZZLE 最大 0.006，CLOUDS 0.003；THUNDERSTORM 19.5 时 60 点里有一点在云顶附近（1286 米），走到 1.5 米时从全亮跳到 0.13，走到约 75 米又跳回。原因（CPU 复算出同样的跳变）：太阳只高 3.7°，这一点上方相邻两行光线的编码深度相差约 8 公里（25618 米对 17648 米）；编码是正指数，5 × 5 平均里深的那条占绝对优势，查询点一移出包含它的过滤窗口，结果就突降。GPU 比 CPU 早半步跳，推测是硬件双线性插值权重的精度，没有证实。这一点本身没有云和雨幕，画面上看不到；复核时 Codex 在附近找到一个有云的点（密度约 0.001），1 米内从 1 降到 0.27，那里的局部阳光只剩 0.02（没有复算）。原作的图心同样直接取视点的水平位置，没有对齐纹素（研究资料 03 第 529–618 行），平均方式也一样，具备同样的条件；同一点在原作里是否也跳没有证实。画面（换噪声前拍的）：相邻两步的平均差 2.88 和 1.84（满值 255），比同一位置重拍的 3.20 和 2.01 还小；两个视角都没拍到跳变的点，只能说这两段画面看不出闪烁，不能排除别处闪烁 |
| 日出日落临界段，固定曝光 | 5.72 到 5.90 时、20.04 到 20.22 时，每 0.01 小时一张 | 亮度逐张连续变化，没有跳变。加渐隐之前 20.19→20.20 时下半屏一步从 63.6 掉到 2.6 |
| 截图目检，画质 Epic | 22 种天气 × 中午和 19.5 时；CLOUDS 5.8 到 20.5 时 12 张（Mode 2，1080p），另有贴地、云中、云上、正上方等 7 个视角 | 日出 5.8 时红、6.1 时金，傍晚 18.8 到 19.8 时金橙，20.1 时云成剪影；20.5 时全黑，见“已知问题”。当时没有原作画面对照 |
| 运动，`-game` 固定 60 帧 | 静止相邻帧、每秒转 30°、每秒走 30 米、6 秒的 CLOUDS→THUNDERSTORM、一小时一秒 | 静止时相邻帧平均差 0.46 到 0.51（满值 255），看不到闪烁；转和走的时候略软，没有拖影；过渡按权重逐步走完 |

原作那一帧（CLOUDS，7.7 时）几条射线的透过率。CPU 一列用原作的条件：原作的视线衰减，带低空薄雾和山区固定云。UE 一列是现在的关卡。

| 像素 | 原作 | CPU，原作条件 | UE |
|---|---|---|---|
| 480,270 | 0.109 | 0.077 | 0.079 |
| 960,540 | 0.733 | 0.733 | 0.990 |
| 960,0 | 0.045 | 0.036 | 0.000 |
| 960,716 | 0.049 | 0.050 | 0.000 |
| 0,540 | 0.614 | 0.339 | 0.543 |

这张表是低空薄雾加回之前测的。960,540 在原作里被低空薄雾挡掉近三成，当时没有薄雾。960,0 和 960,716 是不透光的云，原作在 0.05 停下并把剩下的拉伸，UE 在 0.05 以下直接归零。0,540 对覆盖的算法敏感：原作读 512 格覆盖图，这里逐点计算，同样条件下 CPU 就已经差到 0.339。

## 性能

现在的关卡（2026-12-22，加了地面和配套光照之后；离屏编辑器，1080p，画质 Epic，起点视角，RTX 5090 D；ProfileGPU，三种状态交替测两轮，每轮 5 帧。另有一个会话的离屏 UE 挂着，GPU 占用 2% 到 4%；SUNNY 第一轮在刚加载时测，CLOUDS 第二轮受到干扰，这两轮没有采用）。整帧 GPU 时间，中位数，毫秒：

| 天气、时刻 | 现在 | 去掉地面、天空光和地面云影 | 把 Lumen 开回来 |
|---|---|---|---|
| SUNNY 12 时 | 6.57 | 5.47 | 10.35 |
| SHOWER 8.16 时 | 5.17 | 4.26 | 7.97 |
| RAIN 12 时 | 5.12 | 4.34 | 8.90 |
| THUNDERSTORM 12 时 | 4.27 | 3.59 | 8.49 |
| CLOUDS 19.5 时 | 6.30 | 5.38 | 8.70 |

- 地面和配套光照合计 0.7 到 1.1 毫秒。其中天空光采集 0.15 到 0.4（主要是低分辨率再画一遍云），地面云影 0.007，测光连同遮罩 0.011，和没有遮罩时一样；其余是地面自己的几何、着色和阴影。
- 多用的显存是估算：天空光三张 128 的立方体贴图共约 1.5 MB，测光遮罩 1.6 KB。
- 云和调色的耗时没有变，见下表。只在这一张显卡上测过。

换成 0 到 100 米的起伏地形前后（2026-12-22，同样的机位、分辨率和画质，两种地形交替测两轮，每项 10 帧；这次显卡上别的程序占用约 9%，云也比上表慢，所以只比同一行）。整帧 GPU 时间，中位数，毫秒：

| 天气、时刻 | 时刻不动：起伏 | 时刻不动：原来的浅洼地 | 时刻一直在走：起伏 | 时刻一直在走：原来的浅洼地 |
|---|---|---|---|---|
| SUNNY 12 时 | 9.0 | 8.7 | 12.2 | 14.0 |
| RAIN 12 时 | 6.2 | 5.9 | 10.1 | 10.5 |
| CLOUDS 19.5 时 | 8.0 | 8.2 | 11.9 | 9.6 |

- 时刻不动时两种地形一样，差别在波动以内。
- 时刻在走时，太阳每帧都在转，地面的阴影要每帧重画，两种地形都要多花 1.5 到 5 毫秒；太阳很低时，山的影子拉得长，起伏地形比原来贵约 2 毫秒。
- `r.VolumetricRenderTarget.Mode` 从 2 改成 0 时云的耗时（起伏地形，每项 8 帧，中位数）：RAIN 2.60 → 1.07，THUNDERSTORM 1.85 → 1.39，SUNNY 6.36 → 5.88，CLOUDS 7.7 时 7.51 → 4.80。测的时候另有编辑器开着，单帧波动到 12 毫秒，只能说明没有变贵。没有采用，见“已知问题”。

加地面之前的关卡（2026-12-22，离屏编辑器，1080p，画质 Epic，起点视角，RTX 5090 D；ProfileGPU，每项 6 帧，测的时候没有别的编辑器在跑）：

| 天气、时刻 | 云，中位数（最小到最大） | 改颜色之前 | 云影三张图合计 |
|---|---|---|---|
| SUNNY 12 时 | 3.40（2.52–3.89） | 3.06 | 0.10 |
| SHOWER 8.16 时 | 2.18（1.85–2.44） | 1.93 | 0.13 |
| RAIN 12 时 | 2.34（1.65–2.54） | 1.68 | 0.09 |
| THUNDERSTORM 12 时 | 1.11（0.82–1.23） | 没测 | 0.09 |
| CLOUDS 19.5 时 | 3.29（2.88–4.23） | 没测 | 0.19 |

- 单位毫秒。调色 0.005，UE 自己的色调映射约 0.007。天空大气的全部查找表 0.035 到 0.041，里面包括多出来的两张空气透视体积，没有单独测它们。
- 控制器每帧占 CPU 约 0.2 毫秒，其中算光照加发出三张云影图的绘制约 0.1 毫秒。
- 新增的显存：调色表约 0.3 MiB，两张空气透视体积按 32 × 32 × 16、每格 8 字节估算共约 0.25 MiB。
- 只在这一张显卡上测过。

以下是改颜色之前的测量。

RTX 5090 D，1080p，画质 Epic，`-game`，起点视角，中午，每项取 230 帧的中位数。体积云在 GPU 统计里没有单独一列，“云”是整帧减去关掉云时的 1.4 毫秒。测的时候 Rider 开着，每项的 p10 到 p90 在 3 到 10 毫秒之间，同一天气重复测相差最多 0.6 毫秒，这组数只能当参考。

| 天气 | 云，毫秒 |
|---|---|
| HIGHPRESSURE、SUNNY、MISTY、FOG、SNOWCLEARING、SNOW | 4.0–4.5 |
| CLOUDS、OVERCAST、SLEET、BLIZZARD、SandStorm、SHOWER、WHITEOUT | 3.4–3.9 |
| THUNDER、THUNDERSTORM、HAIL、SNOWLIGHT | 2.8–3.2 |
| OVERCASTDARK、DRIZZLE、RAIN、HURRICANE、GROUNDBLIZZARD | 2.0–2.5 |

- 晴朗少云的天气反而最贵。云材质没有接 Conservative Density，引擎不知道哪里一定是空的，视线在没有云的地方也要走满 768 步、每步算完整的光照；厚云的天气光很快被挡完，提前停下。
- 要省，先降体积云组件的 View Sample Count Scale：从 8 降到 4，RAIN 的云从 2.0 毫秒降到约 1.0 毫秒。

云影图另测（2026-12-21，离屏编辑器，视图 613 × 345，画质 Epic，起点视角；ProfileGPU 的图形队列时间，每项 6 帧的中位数）。测的时候 Rider、Codex 开着，GPU 占用约 9%。

| 天气、时刻 | 覆盖图 | 云影光线 | 过滤 | 三次合计 |
|---|---|---|---|---|
| SUNNY 12 时 | 0.021 | 0.050 | 0.031 | 0.10 |
| RAIN 12 时 | 0.020 | 0.041 | 0.032 | 0.09 |
| THUNDERSTORM 12 时 | 0.019 | 0.040 | 0.032 | 0.09 |
| RAIN 19.5 时 | 0.021 | 0.107 | 0.032 | 0.16 |
| CLOUDS 19.5 时 | 0.021 | 0.144 | 0.031 | 0.20 |

- 单位毫秒。太阳越低，光线在云层里走得越长，云影光线越贵。原作每帧只更新一部分；按方案，三次合计超过 0.5 毫秒才改成分帧更新，这里最多 0.2 毫秒，所以每帧全部重画。
- 三张渲染目标共 9 MiB（512 × 512 RG16F 1 MiB，两张 1024 × 1024 R32F 各 4 MiB），是资产，随云材质和控制器蓝图一起加载，不随视图、灯光或材质数量增加。没有视图时控制器不画，渲染目标仍然在。
- 云材质每一步多读一次云影图。和加云影前的版本交替各测两轮（同一脚本、同一视角、同样 613 × 345，每组 12 帧），只看云通道，五组天气的中位数都低 0.04 到 0.37 毫秒，为什么会低没有查；把三次绘制加进去，正午 RAIN 的合计中位数比加云影前高 0.05 毫秒（1.061 对 1.012），其余四组仍低 0.07 到 0.22 毫秒。这些是云通道和三次绘制的事件时间之和，不等于整帧时间；1080p 下没有重测。

## 已知问题

- **夜里全黑。** 日落后天色逐渐变暗，看天气在 20.3 到 21 时之间全黑，早上对称；22 时到次日 4 时原作的太阳倍率本身就是 0。原作夜里靠月亮和星空，这里没有做。
- **雨雪类天气的天空颜色只对过原作的算法，没有截帧可比。** 2026-12-22 补上每种天气自己的波长之前，DRIZZLE、HURRICANE、HAIL、SLEET、SNOW、BLIZZARD、GROUNDBLIZZARD、WHITEOUT 几乎全天偏色，另有 6 种天气在个别时刻偏色。补上后，UE 的天空和原作算法比，偏得最多的通道一般差 4% 到 14%，最差的是 SNOW 傍晚，蓝色少 29%。SLEET 傍晚仍然偏绿，主要是原作的数据算出来的。
- **UE 的天空蓝色偏少。** 白天少 5% 到 12%，日落前最多少 25%。 原因是引擎算大气透射和多次散射的两张查找表采样很少。调高 `r.SkyAtmosphere.TransmittanceLUT.SampleCount` 并打开 `r.SkyAtmosphere.MultiScatteringLUT.HighQuality` 后，单看天空更接近原作，但薄雾那张截帧的色差从 2.7 变成 5.6，所以没有用。
- **MISTY 的云暗部比截帧略绿。** 和波长无关（截帧那个时刻用的就是基准波长），原因没有查到。
- **两项天空参数没有接。** `sky_scattering_mie_intensity` 只在 THUNDER 6 到 7 时有白天的影响，天空亮度差 3% 到 7%。`sky_scattering_multiple_scattering_intensity` 只有 SandStorm 不是 1，照它关掉多次散射后，UE 的蓝色会比原作少 21%，不接反而只差 6%。
- **太阳圆盘比原作小。** 原作的直径是 2.87 度，这里是 UE 默认的 0.54 度。
- **雷暴、飓风没有截帧可比。** 加地面和原作测光之后亮了约一倍，像不像原作不知道。
- **乌云下的远山发白。** 毛毛雨、雷、雷暴、飓风、冻雨最明显，约 500 米外开始。UE 给地面加的空气不受云影影响，还乘了天气自己的空气距离倍数；云材质读的是同一份空气，单独调地面会连云一起改。雷暴里黄色的亮坡不是这个原因，是真的照到了太阳。
- **山谷里有时有一块像湖的亮斑，边缘很硬。** 起点就看得到，薄雾、雾、雪后放晴、飓风等天气明显。`r.VolumetricRenderTarget.Mode` 2 不把云和地面正确相交：低空薄雾要么整段算在地面前面，要么整段不算。改成 Mode 0 就没有了，22 种天气都试过，云的耗时也没有变贵（见“性能”）；但它是工程设置，会改变别的云关卡，云边也会软一点。2026-12-22 决定不改。
- **云边还有颗粒。** 步数和 `r.VolumetricRenderTarget.Mode` 没有改。实验里 2048 步加 Mode 0 能把颗粒降到四分之一左右，但雨天的云贵一倍多；Mode 是工程设置，会影响别的云关卡。
- **云中的视角颗粒明显。** 相机在云层里（例如 500 米高）时，工程用的四分之一分辨率追踪（`r.VolumetricRenderTarget.Mode` 2）看得出颗粒。
- **日出日落的阳光渐隐是这里加的。** 原作对阳光的大气透射做了 9 个角度的平均，窗口宽度没有取得；这里按太阳圆盘的大小渐隐，见“光照”。

## 和原作的差异

- **光源按原作的公式在 CPU 上算。** 和原作不同的地方：
  - 原作从预先算好的大气查找表里读，这里直接积分：阳光 24 步，天空每个方向 20 步。多次散射也不用表，用均匀的 0.1 份代替。
  - 天空从 80 米高处看，原作按相机高度（截帧里是 81 到 82 米）。
  - 原作在 C42.y 取阳光颜色，C42.y 是天气的云顶。22 种天气里 18 种是 1500 米；SHOWER、HAIL 是 1600 米，SNOWLIGHT 1240 米，GROUNDBLIZZARD 1550 米，这四种这里仍取 1500 米。体积云组件的层顶也是 1.5 公里，云顶高过它的部分画不出来。
  - 原作的光照另外乘三项全局可见度：方向云影图（Vmap）、地形可见度（V地）、高度可见度（V高）。这里做了云影图和高度可见度，见“光照”；关卡里的地面是凑合用的，不是游戏的地形，地形一项没有做。高度可见度的基准高度：唯一一份 M[3] 记录里它是 0，所以“高度减基准高度”的正负号没有记录能确认，这里按字面含义（低于基准高度最暗）接。正午的主要天气基准高度都是 0，早晚有几种天气不是 0（如 CLOUDS 19.5 时 284 米）。
  - 太阳过地平线时，原作的阳光透射是 9 个角度的平均，这里是按太阳圆盘渐隐，见“光照”的光源。
- **云前面的空气逐点加。** 原作按云的代表距离加一次，这里每个采样点各加一次，空气本身用 UE 天空大气的空气透视。被云遮住的比例在路上取 4 点平均。
- **高空薄幕没有前方的大气散射。** 原作在薄幕上也叠了空气透视。
- **测光少了环境那一份。** 原作把画面中间的亮度和周围环境立方的平均亮度按天气混合（多数 30%，薄雾早上 46%，最多 50%），这里只有画面那一份。2026-12-22 试过补上（读天空光实时采集自带的整片天空平均亮度，和三张截帧里游戏自己的数差 6% 到 19%），用户看过效果后决定先不补。没有补的差别：正午上半屏的显示亮度，THUNDER、HURRICANE、SLEET 比补上时亮约 24%，RAIN、DRIZZLE、THUNDERSTORM 约 12%；SUNNY 19.5 时暗约 16%；晴朗的白天没有差别。阵雨 8.16 时那张截帧的色差现在是 6.1，补上是 4.8，另外两张不变。对比图和现成的脚本在 `tmp/rdr2cloud_review/sky_exposure`。原作的像素自己那一份用的是模糊过的亮度，这里直接用像素的亮度：拿截帧调色前的像素复算最终画面，每帧 250 个像素，差的中位数是 0.8 和 1.2（满值 255）。算法见 `tmp/rdr2cloud_review/capture/截帧标定结论.md`。
- **调色少了几项。** 泛光、镜头和夜视效果没有做。`postfx` 里 THUNDERSTORM 的 middle_bottom_midpoint 和 FOG 的 middle_col_fade 没有接。
- **调色表的地区是选定的。** 原作按玩家所在地区取气温和湿度，这里固定按一个地区算，见“调色”。
- **云影图的改动。** 原作常规云影光线（分帧更新用的那一版）的数学过程照搬：投影、球交、抖动、步进、深度递推、指数编码、过滤、查图和乘到哪几项。以下几处不同，或没有原作的运行时数据确认：
  - 原作追踪 2048 × 2048 条光线，两次过滤后云读 1024 那一级；这里直接追踪 1024 × 1024，再做同样范围的 5 × 5 平均，所以每个查询格背后是 1 条光线而不是 4 条。CPU 对照：RAIN、OVERCAST、THUNDERSTORM 正午和 RAIN 16.7 时，25 个约 66 米高的点（抖动取常数 0.5），两种做法的中位数最多差 1e-6，同一点最多差 0.0012。复核时另取 19.5 时 RAIN、THUNDERSTORM 有云或雨幕的 150 点，同一点最多差约 0.04（Codex 的离线计算，没有复算）。
  - 原作每帧只更新 1/16 的光线，满足某些条件才全部重画；这里每帧全部重画。原作另有高质量版本（多一组小尺度采样）和另一种过滤配置，没有做。
  - 光线起点的抖动用原作的蓝噪声 blue_noise_64（研究资料 `Textures/Related`，64 × 64 × 32 层，R16）第 0 层，导入成 16 位灰度贴图 `T_RDR2Weather_BlueNoise`，按纹素读、取小数部分，和原作一样。原作这里读的是 g_BlueNoise 的第 0 层，名称、尺寸和格式都吻合，但实际绑定的是哪张贴图没有记录。噪声每 64 个纹素重复一次：原作追踪 2048 时在图面上是 312.5 米，这里追踪 1024 是 625 米。
  - 没碰到云顶的判断：原作用 −1 标记没碰到，较小的根恰好等于 −1 时也当成没碰到；这里只看判别式，两者只在根正好等于 −1.0 时不同。
  - 地面高度 −57 米取自原作接收数据里的世界下界（研究资料 `ReceiverInputs.json`，两次读取 9 个槽都是 −57），没有逐帧确认所有地图都一样。天气图 B 通道：原作读它，研究资料恢复的源贴图 Alpha 全是 0，这里按 0；没有原作同一帧的天气图读回。
  - 只按太阳方向画。原作在三个光源方向里选权重最大的一个，夜里可能换成别的光，这里没有做。
  - 图跟着上一帧登记的第一个透视视图走，晚一帧。编辑器在判断视口这一帧画不画之前就登记它的位置，所以同时开着几个透视视口时，跟的不一定是画出来的那个。编辑器和 PIE 的控制器共用同一组渲染目标，两边都在画时后画的盖掉先画的。
- **透过率的截止。** 原作在剩下 0.05 的光时停下，并把 0.05 到 1 拉伸到 0 到 1；UE 在 0.05 以下直接归零，不拉伸。
- **没有做：** 雨雪粒子、闪电、云灯、彩虹、谷地雾（属于游戏地图）、游戏的地形、第三路强制天气、阵风。
- **风速不随时刻变化。** 取原作最小和最大风速的中间值。
- **覆盖逐点计算。** 原作每帧先画一张 512 格的覆盖图再插值，差别见核对结果。
- **最近 160 米没有云和雨幕。** 原作由另一套近处体积处理。
- HURRICANE 一类的云形和 CPU 公式一致，但没有原作画面可以确认。
- 假定 1 个游戏单位等于 1 米。

## 数据来源

预设、贴图都取自游戏（研究资料在 `Documents/Codex/2026-12-19/rdr2-clouds-…/outputs`），只能本地对照，不能进公开仓库或成品。`/tmp` 被 git 忽略，但插件的 `Content` 会进版本管理，提交和推送之前先确认仓库不公开。插件内容也没有加进 `DirectoriesToNeverCook`，打包前要处理。

预设参数来自 `update_1.rpf` 里各天气的 timecycle 文件（GLOBAL 区域，每天 13 个关键点），风来自 `weather.xml`，太阳轨道来自 `time.xml` 和 `visualsettings.dat`。空气参数和调色参数来自同一批文件的 `sky_scattering_*`、`postfx_*`；气温来自 `weatherTemperatureConfig.xml`，地区修正来自 `regionTemperatureInfo.xml`，调色表来自 `lutpostfx.ytd`。

## 材质参数

这些参数不随天气变化，在材质实例里调。C 编号是研究资料 `C113.csv` 里的常量行。

| 分组 | 参数 | 来源 |
|---|---|---|
| 01 空间 | WorldAnchor | C0 |
| | CloudBase、CloudThickness、WeatherMapSize | C42、C43.w |
| | PlanetRadius | 原作固定值，318 公里。只弯云层，和关卡天空大气的 6360 公里无关 |
| 02 云形 | CoverageOffset | C53、C54 |
| | LargeNoiseOffset、LargeNoisePeriod | C60、C58.y |
| | MountainClouds | 原作山区云修饰项，三次运行时记录都是 1 |
| 03 侵蚀 | DetailNoiseOffset、DetailNoisePeriod、WarpPeriod | C59、C58.x、C70.w |
| 04 光照 | SkySampleHeight | 着色器固定值，100 米 |
| | CloudShadowMap | 控制器每帧画的云影图 `RT_RDR2Weather_CloudShadow`，不需要换 |
| 05 高空云 | CirrusAltitude、CirrusPeriod、CirrusOffset | C85.w、C80.zw、C83 |
| 07 调色 | LookTables | 原作的九张调色表拼成的 `T_RDR2Weather_LookTables` |

## 预设参数

参数集合的标量和预设的行同名。原作字段带 `#2` 的是同名字段的第二次出现。

| 参数 | 原作字段 | 含义 |
|---|---|---|
| FirstCoverageStart | `cloud_horizontal_shape_0_y` | 第一层云的噪声从这个值开始有云。 |
| FirstCoverageFull | `cloud_horizontal_shape_0_z` | 第一层云的噪声到这个值完全有云。 |
| SecondCoverageStart | `cloud_horizontal_shape_1_y` | 第二层云的噪声从这个值开始有云。 |
| SecondCoverageFull | `cloud_horizontal_shape_1_z` | 第二层云的噪声到这个值完全有云。 |
| FirstNoiseWeightB | `cloud_horizontal_shape_octave_0_x` | 第一层云里噪声 B 通道的权重。 |
| FirstNoiseWeightR | `cloud_horizontal_shape_octave_0_y` | 第一层云里噪声 R 通道的权重。 |
| FirstNoiseWeightG | `cloud_horizontal_shape_octave_0_z` | 第一层云里噪声 G 通道的权重。 |
| SecondNoiseWeightB | `cloud_horizontal_shape_octave_1_x` | 第二层云里噪声 B 通道的权重。 |
| SecondNoiseWeightR | `cloud_horizontal_shape_octave_1_y` | 第二层云里噪声 R 通道的权重。 |
| SecondNoiseWeightG | `cloud_horizontal_shape_octave_1_z` | 第二层云里噪声 G 通道的权重。 |
| FirstNoiseLowB | `cloud_horizontal_shape_noise_bounds_0_r_x` | 第一层云里噪声 B 通道重映射的下界。 |
| FirstNoiseHighB | `cloud_horizontal_shape_noise_bounds_0_r_y` | 第一层云里噪声 B 通道重映射的上界。 |
| FirstNoiseLowG | `cloud_horizontal_shape_noise_bounds_0_b_x` | 第一层云里噪声 G 通道重映射的下界。 |
| FirstNoiseHighG | `cloud_horizontal_shape_noise_bounds_0_b_y` | 第一层云里噪声 G 通道重映射的上界。 |
| SecondNoiseLowB | `cloud_horizontal_shape_noise_bounds_1_r_x` | 第二层云里噪声 B 通道重映射的下界。 |
| SecondNoiseHighB | `cloud_horizontal_shape_noise_bounds_1_r_y` | 第二层云里噪声 B 通道重映射的上界。 |
| SecondNoiseLowG | `cloud_horizontal_shape_noise_bounds_1_b_x` | 第二层云里噪声 G 通道重映射的下界。 |
| SecondNoiseHighG | `cloud_horizontal_shape_noise_bounds_1_b_y` | 第二层云里噪声 G 通道重映射的上界。 |
| ClearCenterStart | `cloud_map_erosion_0_x#2` | 第二层云在地图中心留空，离中心这么远开始出现。单位是半张地图，负数表示不留空。 |
| ClearCenterEnd | `cloud_map_erosion_0_y#2` | 第二层云在地图中心留空，离中心这么远完全出现。 |
| FirstRegionR | `cloud_region_mask_0_x` | 第一层云加上区域遮罩 R 的份量。 |
| SecondRegionR | `cloud_region_mask_1_x` | 第二层云加上区域遮罩 R 的份量。 |
| SecondRegionG | `cloud_region_mask_1_y` | 第二层云加上区域遮罩 G 的份量。 |
| SecondRegionB | `cloud_region_mask_1_z` | 第二层云加上区域遮罩 B 的份量。 |
| SecondRegionA | `cloud_region_mask_1_w` | 第二层云加上区域遮罩 A 的份量。 |
| CloudTop | `cloud_height_top` | 云顶高度，米。以上没有云也没有雨幕。 |
| WindShear | `cloud_wind_shear` | 云顶比云底顺风偏出的水平距离，米。 |
| BaseNoiseLow | `cloud_large_noise_low_y` | 云底处大尺度噪声重映射的下界。越高云越少。 |
| BaseNoiseHigh | `cloud_large_noise_low_z` | 云底处大尺度噪声重映射的上界。 |
| TopNoiseLow | `cloud_large_noise_high_y` | 云顶处大尺度噪声重映射的下界。越高云越少。 |
| TopNoiseHigh | `cloud_large_noise_high_z` | 云顶处大尺度噪声重映射的上界。 |
| FirstSoftStart | `cloud_type_smooth_0_x` | 第一层云边缘过渡的起点。 |
| FirstSoftEnd | `cloud_type_smooth_0_y` | 第一层云边缘过渡的终点。和起点隔得越开，云边越软。 |
| SecondSoftStart | `cloud_type_smooth_x` | 第二层云边缘过渡的起点。 |
| SecondSoftEnd | `cloud_type_smooth_y` | 第二层云边缘过渡的终点。 |
| ErosionTopLow | `cloud_detail_noise_low_x` | 细节类型为 0 处侵蚀重映射的上界。越大密度越低。 |
| ErosionTopHigh | `cloud_detail_noise_high_x` | 细节类型为 1 处侵蚀重映射的上界。 |
| WarpLow | `cloud_detail_noise_low_y` | 细节类型为 0 处的扰动强度，单位是小尺度噪声周期。 |
| WarpHigh | `cloud_detail_noise_high_y` | 细节类型为 1 处的扰动强度。 |
| RainScale | `localized_fog_density_mult_raymarch` | 雨幕密度的倍率，和 RainDensity 相乘。 |
| RainLightExtinction | `local_absorption` | 只有雨幕没有云的地方，光按雨幕密度衰减的速度。 |
| RainDensity | `rain_density_falloff` | 云下雨幕的密度，每米。 |
| RainThreshold | `rain_threshold` | 第二层云的覆盖超过它的地方才有雨幕。 |
| SkyExtinction | `ambient_absorption` | 天空光衰减。越大云底和云内越暗。 |
| SkyOwnDensityRelief | `ambient_absorption_local` | 天空光衰减里保留当前点自身密度的比例。 |
| SunExtinction | `direct_light_absorption` | 云内阳光衰减。越大背光面越黑。 |
| ThinDarkening | `powder_exponent` | 稀薄处变暗的速度。越小云边越暗。 |
| LightStepLength | `direct_light_absorption_dist` | 受光采样的基准距离，米。 |
| SunDirectionWeight | `direct_light_absorption_zenith_bias` | 受光采样方向里太阳所占的比例。0 是正上方。 |
| PhaseForward | `anisotropy_high_density` | 阳光前向散射的程度。越大，太阳附近的亮边越集中。 |
| WideLobeGain | `anisotropy_low_mult` | 宽瓣散射的倍率。 |
| WideLobeThinGain | `secondary_phase_density_mult` | 宽瓣散射在稀薄处的倍率。 |
| BackLightFloor | `backscatter_intensity` | 浓密处的相位下限。越大背着太阳看的云越亮。 |
| BackLightDensity | `density_backscatter_ratio` | 相位下限达到最大时的密度。 |
| HeightShadowAmount | `local_atmosphere_fog_shadow_amount` | 低处压暗的强度。0 不压暗，1 在基准高度以下全黑。 |
| HeightShadowBase | `fog_shadow_base_height` | 低处压暗最强的高度，米。再往下都一样暗。 |
| HeightShadowFalloff | `fog_shadow_falloff` | 从基准高度往上多少米压暗减到 0。 |
| CloudShadowExponent | `cloud_shadow_exponent` | 云影图的压暗速度：深度按 e^(它 ÷ 318000 × 深度) 编码。越大，挡光处下面越快变暗。 |
| CloudShadowBase | `cloud_shadow_base` | 云影图以外的值，平方之前的：图的外圈 10% 渐变到它，再和图内一样平方、取不低于 1 − CloudShadowStrength。 |
| CloudShadowDarkening | `cloud_shadow_darkening_fog` | 云影加深：可见度乘 1 + 它再减去它。越大阴影越黑、边越硬。 |
| CloudShadowStrength | `cloud_shadow_alpha_scattering` | 云影最多挡掉多少阳光。云影可见度不低于 1 − 它。 |
| HighHazeDensity | `cloud_cirrostratus_density` | 高空薄幕在地平线处的不透明度。 |
| HighHazeFalloff | `cloud_cirrostratus_falloff` | 高空薄幕从地平线往上变淡的速度。 |
| CirrusAmountR | `cloud_cirrus_density_x` | 卷云贴图 R 那种云的份量。 |
| CirrusAmountG | `cloud_cirrus_density_y` | 卷云贴图 G 那种云的份量。 |
| CirrusForward | `anisotropy_cirrus` | 高空云的前向散射程度。 |
| CirrusPhaseFloor | `phase_min_cirrus` | 卷云的相位下限。 |
| HazeHeight | `fog_height` | 低空薄雾在这个高度以下最浓，米。 |
| HazeFalloff | `fog_falloff` | 低空薄雾从 HazeHeight 往上多少米减到 0。 |
| HazeDensity | `fog_density` | 低空薄雾最浓处的密度，每米，还要乘 RainScale。 |
| GradeTop | `postfx_grad_top_col_mult` | 调色前画面顶端的亮度倍率。 |
| GradeMiddle | `postfx_grad_middle_col_mult` | 调色前画面中间的亮度倍率。 |
| GradeBottom | `postfx_grad_bottom_col_mult` | 调色前画面底端的亮度倍率。 |
| GradeMidpoint | `postfx_grad_midpoint` | GradeMiddle 在画面多高的位置，从顶端往下，0 到 1。 |
| VignetteKept | `postfx_vignette_intensity` | 暗角最深处保留的亮度。 |
| Temperature | `temperature` | 气温，摄氏度。和湿度一起选调色表。 |
| Humidity | `humidity` | 湿度。和气温一起选调色表。 |
| ExposureOffset | `postfx_exposure` | 自动曝光加多少档。 |
| ExposureFloor | `postfx_exposure_min` | 曝光的下限，2 的幂：亮度（尼特）乘 2 的这个次方后进色调曲线。明亮的白天停在下限。 |
| LocalExposure | `postfx_exposure_perpixel_amount` | 曝光里按每个像素自己的亮度定的那一份，0 到 1。 |

控制器用来算空气和光源、不写进参数集合的参数：

| 参数 | 原作字段 | 含义 |
|---|---|---|
| SunOutput | `sky_scattering_sun_intensity_multiplier` | 太阳在大气层外的强度倍率。夜里是 0。 |
| GasDivisor | `sky_scattering_molecule_desnity_scaler` | 空气散射系数要除以它。越大空气越稀。 |
| GasWavelengthR | `sky_scattering_red_wavelength` | 红色通道的波长，纳米。空气散射和波长的四次方成反比：越短，天空里的红色越多。 |
| GasWavelengthG | `sky_scattering_green_wavelength` | 绿色通道的波长，纳米。 |
| GasWavelengthB | `sky_scattering_blue_wavelength` | 蓝色通道的波长，纳米。 |
| GasTintR | `sky_scattering_sky_col_r` | 空气散射光的染色 R。 |
| GasTintG | `sky_scattering_sky_col_g` | 空气散射光的染色 G。 |
| GasTintB | `sky_scattering_sky_col_b` | 空气散射光的染色 B。 |
| Ozone | `sky_scattering_ozone_concentration` | 臭氧浓度倍率。 |
| ParticleDensity | `sky_scattering_aerosol_density_scale` | 霾的浓度倍率。 |
| ParticleGain | `sky_scattering_aerosol_absorption_scale` | 霾的浓度再乘 1 加它。 |
| ParticleTintR | `sky_scattering_sun_col_r` | 霾散射光的染色 R。 |
| ParticleTintG | `sky_scattering_sun_col_g` | 霾散射光的染色 G。 |
| ParticleTintB | `sky_scattering_sun_col_b` | 霾散射光的染色 B。 |
| ParticleHeight | `sky_scattering_aerosol_height` | 霾往上变稀到 1/e 的高度，千米。 |
| ParticleForward | `sky_scattering_mie_scatter` | 霾的前向散射程度。 |
| AirDistanceScale | `sky_scattering_far_clip_multiplier` | 空气看起来有多厚：视线上的距离乘它。 |
| AirKeptInShadow | `sky_scattering_shadow_filter` | 云影里的空气保留多少自己的光。 |
| SunColorR | `direct_light_color_r` | 阳光染色 R。 |
| SunColorG | `direct_light_color_g` | 阳光染色 G。 |
| SunColorB | `direct_light_color_b` | 阳光染色 B。 |
| SunStrength | `direct_light_intensity` | 阳光倍率。 |
| SunTintKept | `dir_transmittance_col_mult` | 云上的阳光保留多少大气颜色。0 是白光。 |
| SunDimmingKept | `dir_transmittance_intensity_mult` | 云上的阳光保留多少大气衰减。0 是不衰减。 |
| SkyColorR | `sky_col_r` | 天空光染色 R。 |
| SkyColorG | `sky_col_g` | 天空光染色 G。 |
| SkyColorB | `sky_col_b` | 天空光染色 B。 |
| SkyStrength | `sky_intensity` | 天空光倍率。 |
| SkyDarkening | `fog_isotropic_phase` | 天空光要除以它。 |
| CirrusDimming | `cirrus_dir_transmittance_intensity_mult` | 高空云上的阳光保留多少大气衰减。 |
| FillStrength | `dir_light_scattering_strength` | 天顶附近的天空给云补光的倍率。 |

控制器只用来移动云、不写进参数集合的参数：

| 参数 | 原作字段 | 含义 |
|---|---|---|
| WindSpeed | `weather.xml` 的 WindMin、WindMax | 风速，米每秒。取原作最小和最大风速的中间值。 |
| WindFromDirection | `weather.xml` 的 WindAngle | 风的来向，度，从正北顺时针量。 |
| LargeWindScale | `large_scale_wind_velocity_scale` | 大尺度噪声的移动倍率。 |
| LargeRiseSpeed | `large_scale_wind_vertical_speed` | 大尺度噪声的上升速度，米每秒。 |
| DetailWindScale | `cloud_detail_wind_velocity_scale` | 小尺度噪声的移动倍率。 |
| DetailRiseSpeed | `cloud_detail_wind_vertical_speed` | 小尺度噪声的上升速度，米每秒。 |
| ProfileRow | `cloudtypeatlas` 的列号 | 高度剖面贴图里这种天气的行，从 0 数。 |

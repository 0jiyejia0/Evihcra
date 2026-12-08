<p align="center"><b>简体中文</b> · <a href="BOUNDS_PROOF_EN.md">English</a></p>

# Evihcra 压缩率上下限的数学证明与实验验证

本文基于 Evihcra（`v0.1.3`）核心源码（[`src/core/codec.cpp`](../src/core/codec.cpp)、[`src/core/bloatli.cpp`](../src/core/bloatli.cpp)、[`src/core/archive.cpp`](../src/core/archive.cpp)），对其支持的全部 6 类编码引擎给出压缩率上下限的严格数学证明，并附独立验证脚本 [`tests/bounds_proof.py`](../tests/bounds_proof.py) 供本地复现校验。

---

## 目录

- [1. 形式化定义与约束](#1-形式化定义与约束)
- [2. 各编码引擎渐近上下限总览](#2-各编码引擎渐近上下限总览)
- [3. DEFLATE 与 GZIP](#3-deflate-与-gzip)
- [4. BZip2 与多米诺链全局最优性定理](#4-bzip2-与多米诺链全局最优性定理)
- [5. Bloatli（Brotli / RFC 7932）](#5-bloatlibrotli--rfc-7932)
- [6. LZMA2 与 XZ](#6-lzma2-与-xz)
- [7. 有限长度、多文件容器与 Office 重编码边界](#7-有限长度多文件容器与-office-重编码边界)
- [8. 独立复现与验证](#8-独立复现与验证)

---

## 1. 形式化定义与约束

设非空原始输入 $x$ 的有效载荷总字节数为 $n = \lvert x \rvert \ge 1$（空文件与空目录不计入分母 $n$），$E(x)$ 为 Evihcra 在指定格式与配置下生成的完整归档字节流。项目定义的比例为：

$$
R(x) = \frac{\lvert E(x) \rvert}{\lvert x \rvert} \times 100\%
$$

固定编码引擎 $\mathcal{C}$ 与其合法配置集合 $\Theta_{\mathcal{C}}$，单文件输入在 $n \to \infty$ 下的极限极值（消除固定容器头尾常数 $C/n \to 0$）称为**渐近压缩率下限**与**渐近压缩率上限**：

$$
R_{\min}^{\mathcal{C}} = \liminf_{n \to \infty} \min_{\lvert x \rvert = n,\, \theta \in \Theta_{\mathcal{C}}} R_{\mathcal{C},\theta}(x), \qquad
R_{\max}^{\mathcal{C}} = \limsup_{n \to \infty} \max_{\lvert x \rvert = n,\, \theta \in \Theta_{\mathcal{C}}} R_{\mathcal{C},\theta}(x)
$$

本文所有上界均在项目的**无无效填充规则**下讨论：

1. 不附加解码器忽略的尾随字节、注释/扩展元数据字段（如 GZIP `FCOMMENT` / `FEXTRA`）或可跳过元数据块（如 Brotli `METADATA` 块）；
2. 除协议唯一必需的流结束标志外，每个数据块、成员或流至少产出 $1$ 字节原始正文（即有效块数 $k \le n$）；
3. 码表编码采用最短单调路径（禁止 BZip2 差分编码中无意义的 $+1/-1$ 往复抖动），且不写入多余未使用的选择器（BZip2 `nSelectors = 1`）。

---

## 2. 各编码引擎渐近上下限总览

| 编码引擎 / 格式 | Evihcra 渐近下限 $R_{\min}$ | Evihcra 渐近上限 $R_{\max}$ | 单字节主项（下限 / 上限） |
|---|---:|---:|---|
| **Bloatli** (`.br`) | **100.0000916%** | 95987.5% ~ 96250% | $8 + 123 / 2^{24}\text{ b/B}$ / $7679 \sim 7700\text{ b/B}$ |
| **LZMA2** (`7z`) | 100.00458% | 1200% | $1 + 3/65536\text{ B/B}$ / $12\text{ B/B}$ |
| **XZ** (`.xz`) | 100.00458% | 11200% | $1 + 3/65536\text{ B/B}$ / $112\text{ B/B}$（多 Stream） |
| **DEFLATE** (`zip`/`7z`/`zlib`) | 112.5% | 28950% | $9\text{ b/B}$ / $2316\text{ b/B}$ |
| **GZIP** (`.gz`) | 112.5% | 31000% | $9\text{ b/B}$ / $310\text{ B/B}$（多 Member） |
| **BZip2** (`.bz2`/`zip`/`7z`) | 12725% | **522300%** | $1018\text{ b/B}$ / $41784\text{ b/B}$ |

> **全局结论（单文件普通输入，$n \to \infty$）**：
> - 全局下确界为 Bloatli 0 级的 **$100.0000916\%$**（所有普通非空输入恒有 $R(x) > 100\%$）；
> - 全局最高上限为 BZip2（6 组多米诺链）的 **$522300\%$**（5223 倍）。

---

## 3. DEFLATE 与 GZIP

对应源码：[`src/core/codec.cpp`](../src/core/codec.cpp) 中的 `Book`、`plan_deflate` 与 `plan_gzip`。

### 定理 1（Evihcra DEFLATE 精确下限）

对任意 $n \ge 1$，Evihcra 输出的原始 DEFLATE 流满足：

$$
\lvert E_{\mathrm{DEFLATE}}(x) \rvert \ge \left\lceil \frac{9n + 1107}{8} \right\rceil \implies R_{\min}^{\mathrm{DEFLATE}} = \frac{9}{8} \times 100\% = \mathbf{112.5\%}
$$

**证明**：Evihcra 仅发射动态哈夫曼块（`BTYPE=2`），禁用 LZ77 匹配，可选码表为 7 个标准码表 `book_for(w)`（$w \in \{9,\dots,15\}$）与 1 个最宽码表 `fat_book()`（$w=15$），块数 $k \in [1, n]$。在最小码表 `book_for(9)` 中，256 个字面量码长均为 $9$，EOB（符号 256）码长为 $1$，1 个距离符号码长为 $1$（满足 Kraft 等式 $256 \cdot 2^{-9} + 2^{-1} = 1$）；码长编码树前 13 项长 4、后 6 项长 5（$13 \cdot 2^{-4} + 6 \cdot 2^{-5} = 1$）。单块头开销为：

$$
O_{\mathrm{lean}}(9) = \underbrace{3 + 5 + 5 + 4 + 19 \times 3}_{74\text{ b 固定字段}} + \underbrace{1}_{\text{EOB}} + \underbrace{(256 + 1 + 1) \times 4}_{1032\text{ b 码表描述}} = 1107\text{ bits}
$$

对一切 $w \in \{9,\dots,15\}$ 有 $w \ge 9$ 且块头开销 $\ge 1107$（$O_{\mathrm{lean}}(10\text{--}15)$ 依次为 $1111, 1115, 1119, 1379, 1383, 1387$，$O_{\mathrm{fat}} = 2301$）。结合 $k \ge 1$ 即得下界，当 $k = 1, w = 9$ 时取等。$\blacksquare$

> **CLI 提示**：单独指定 `--pure` 而不指定 `--target` 时，`plan_deflate` 仍以默认目标 `300%` 选择单块最接近的 $w=15$ 码表（渐近 $187.5\%$）；需显式配合 `--target 100` 才会落到真正的 $w=9$ 下界（$112.5\%$）。

### 定理 2（RFC 1951 动态块精确紧上界与 Evihcra DEFLATE 上限）

在无无效填充、每块至少产出 $1$ 字节正文且遵守 RFC 1951 有效符号范围（$\mathrm{HLIT}+257 \le 286$，有效距离符号 $\mathrm{HDIST}+1 \le 30$）的约束下，任意合法 DEFLATE 动态块流满足：

$$
\lvert E_{\mathrm{DEFLATE}}(x) \rvert \le \left\lceil \frac{2316\,n}{8} \right\rceil = \lceil 289.5\,n \rceil \implies R_{\max}^{\mathrm{DEFLATE}} = \mathbf{28950\%}
$$

**证明**：考察任意产出 $m \ge 1$ 字节正文的合法 RFC 1951 动态哈夫曼块：

1. **固定头字段**：`BFINAL`(1) + `BTYPE`(2) + `HLIT`(5) + `HDIST`(5) + `HCLEN`(4) + 至多 19 个 3 位码长编码长度(57) $\le 74$ bits。
2. **码长表描述**：总符号数 $M = (\mathrm{HLIT}+257) + (\mathrm{HDIST}+1) \le 286 + 30 = 316$。码长编码树的码长以 3 位无符号整数给出，故任意码长符号长度 $\le 7$ bits：
   - 直接写出单个码长（值 $0 \sim 15$）：至多 $7$ bits/项；
   - 游程符 16（重复前值 $3 \sim 6$ 次，附 2 位）：至多 $7 + 2 = 9$ bits，均摊 $\le 9/3 = 3 < 7$ bits/项；
   - 游程符 17（重复零 $3 \sim 10$ 次，附 3 位）：至多 $7 + 3 = 10$ bits，均摊 $\le 10/3 \approx 3.33 < 7$ bits/项；
   - 游程符 18（重复零 $11 \sim 138$ 次，附 7 位）：至多 $7 + 7 = 14$ bits，均摊 $\le 14/11 \approx 1.27 < 7$ bits/项。

   因此任何游程编码均严格减少比特数，码表描述严格 $\le 316 \times 7 = 2212$ bits。
3. **块内负载与结束符**：字面量与 EOB 码长均 $\le 15$ bits。若改用 LZ77 匹配，单条匹配至少产出 3 字节，至多耗 $15+5+15+13 = 48$ bits（均摊 $16$ bits/B），远低于拆块带来的 $2301$ bits 块头增益。故每块恰承载 $m=1$ 字节（$k=n$）时均摊最大，单字节严格上界为：

$$
74 + 2212 + 15 + 15 = 2316\text{ bits/byte}
$$

**等号可达性（`fat_book()`）**：令 256 个字面量 + EOB 共 257 项码长为 15；剩余 Kraft 空间 $32768 - 257 = 32511$ 二进制恰含 14 个 `1`，分配给 14 个未用长度符号补齐 Kraft 和为 1，其余补 0 至 286 项；30 个距离符号取 2 项长 4、28 项长 5（$2 \cdot 2^{-4} + 28 \cdot 2^{-5} = 1$）；码长编码树令 $0 \sim 15$ 全取最大码长 7，未使用的 $16, 17, 18$ 取 $1, 2, 3$，满足 $16 \cdot 2^{-7} + 2^{-1} + 2^{-2} + 2^{-3} = 1$。上述上界全部同时取等。$\blacksquare$

> **注（关于 `33100%` 与 `HDIST=31`）**：即使宽容允许 RFC 1951 保留未定义的距离码 30、31（`HDIST=31`），单字节也仅多 $2 \times 7 = 14$ bits，即 $2330/8 = 291.25\text{ B/B}$ ($29125\%$)。早期介绍文章中的 $33100\%$ 为未扣紧 7-bit 码长约束的粗上界。

### 推论 1（GZIP 多 Member 串联上限）

RFC 1952 允许多个独立 gzip member 直接拼接。每字节单独封装为 1 个 member：10 B 头 + 2 B 受校验 `FHCRC` + $\lceil 2316/8 \rceil = 290$ B 字节对齐 `fat_book` 流 + 4 B CRC32 + 4 B ISIZE $= \mathbf{310\text{ B/B}}$，故：

$$
\lvert E_{\mathrm{GZIP}}(x) \rvert \le 310\,n \implies R_{\max}^{\mathrm{GZIP}} = \mathbf{31000\%}
$$

单 member 最小下限仍为 $R_{\min}^{\mathrm{GZIP}} = \mathbf{112.5\%}$。

---

## 4. BZip2 与多米诺链全局最优性定理

对应源码：[`src/core/codec.cpp`](../src/core/codec.cpp) 中的 `Bzip2Tables` 与 `plan_bzip2`。

BZip2 全流外框固定为 14 B（4 B `BZh9` + 6 B EOS + 4 B 组合 CRC）。单个数据块当 256 种字节全部标记 `inUse` 时，字母表大小为 $M = 258$，固定块头位长为：

$$
48\,(\text{魔数}) + 32\,(\text{CRC}) + 1\,(\text{randomised}) + 24\,(\text{origPtr}) + 16\,(\text{inUse16}) + 256\,(\text{inUse}) + 3\,(g) + 15\,(\text{nSelectors}=1) = 395\text{ bits}
$$

### 定理 3（Evihcra BZip2 精确下限）

在 Evihcra 的 BZip2 模板中，即使在 `--pure` 最小模式下仍强制每字节 1 块（`blocks = n`），使用 $g = 2$ 张 `flat` 码表（256 个数据符号长 9，`RUNB` 与 `EOB` 长 2，单表差分编码 305 b），每块精确占 $395 + 2 + 2 \times 305 + 9 + 2 = 1018\text{ bits} = 127.25\text{ B}$：

$$
\lvert E_{\mathrm{BZip2}}(x) \rvert \ge 14 + \left\lceil \frac{1018\,n}{8} \right\rceil \implies R_{\min}^{\mathrm{Evihcra\text{-}BZip2}} = \mathbf{12725\%}
$$

### 定理 4（BZip2 258 符号单表总变差全局最优定理）

设 $l = (l_0, \dots, l_{257}) \in \{1, \dots, 20\}^{258}$ 为满足 Kraft 等式 $\sum_{i=0}^{257} 2^{-l_i} = 1$ 的任意 BZip2 规范哈夫曼码长序列。在最短单调差分编码下，单表比特长度为：

$$
L(l) = 5 + 258 + 2\sum_{i=1}^{257} \lvert l_i - l_{i-1} \rvert = 263 + 2\,TV(l)
$$

则总变差的严格全局最大值为 $TV_{\max} = \mathbf{3315}$，单表最大位长严格为 $L_{\max} = 263 + 2 \times 3315 = \mathbf{6893\text{ bits}}$，唯一最优多重集为：

- 129 个短码：$3 \times 6,\ 121 \times 7,\ 8,\ 9,\ 10,\ 11,\ 12$（和为 $915$）；
- 129 个长码：$13,\ 128 \times 20$（和为 $2573$）。

**证明**：

**第一步（排列重排上界）**：将 $l$ 升序排为小半部 $x_1 \le \dots \le x_{129}$ 与大半部 $y_1 \le \dots \le y_{129}$。将每一项 $\lvert l_i - l_{i-1} \rvert = \max(l_i, l_{i-1}) - \min(l_i, l_{i-1})$ 展开，256 个内部元素净系数 $\in \{-2, 0, +2\}$，2 个端点净系数 $\in \{-1, +1\}$，正负总权重均为 257。由重排不等式立得：

$$
TV(l) \le 2\sum_{j=1}^{129} y_j - 2\sum_{j=1}^{129} x_j - (y_1 - x_{129})
$$

当且仅当大小半部严格交替排列、且两端点分别取 $x_{129}$ 与 $y_1$ 时取等。

**第二步（Kraft 整数最优解）**：作代换 $u_i = 20 - l_i \in \{0,\dots,19\}$（降序排列），约束化为 $\sum_{i=1}^{258} 2^{u_i} = 2^{20}$，目标化为最大化：

$$
\Phi(u) = \left(2\sum_{i=1}^{128} u_i + u_{129}\right) - \left(u_{130} + 2\sum_{i=131}^{258} u_i\right)
$$

记后半部权重和 $S_{\mathrm{high}} = \sum_{i=130}^{258} 2^{u_i} \ge 129$，前半部权重和 $R = 2^{20} - S_{\mathrm{high}}$。

1. **当 $S_{\mathrm{high}} > 2^{16}$ 时**：此时 $R < 15 \cdot 2^{16}$。由 $t \mapsto 2^t$ 的严格凸性及 Jensen 不等式：

   $$
   2^{\frac{1}{129}\sum_{i=1}^{129} u_i} \le \frac{R}{129} < \frac{15 \cdot 2^{16}}{129} \implies \sum_{i=1}^{129} u_i < 129\log_2\!\left(\frac{15 \cdot 2^{16}}{129}\right) < 1663.55
   $$

   同时，将某项 $u_i$ 由 $0$ 增至 $a$ 增加权重 $2^a - 1$、增加惩罚项 $C_{\mathrm{high}} = u_{130} + 2\sum_{i=131}^{258} u_i$ 至少 $a$。因 $S_{\mathrm{high}} = 128 + 2^{16} = 65664$ 的最小代价为 $16$，故 $S_{\mathrm{high}} > 65664$ 时必有 $C_{\mathrm{high}} \ge 17$（而 $S_{\mathrm{high}} \in (2^{16}, 65664]$ 直接检算均 $< 3315$），于是：

   $$
   \Phi(u) \le 2\sum_{i=1}^{129} u_i - C_{\mathrm{high}} < 2 \times 1663.55 - 17 = 3310.1 < 3315
   $$

2. **当 $129 \le S_{\mathrm{high}} \le 2^{16}$ 时**：固定 $R = 2^{20} - S_{\mathrm{high}}$，将 $R$ 从其唯一二进制展开出发重复执行拆分 $2^k \to 2^{k-1} + 2^{k-1}$ 至 129 项。每次拆分使 $\sum u_i$ 净增 $(2k-2) - k = k - 2$，因此**贪心拆分当前最大幂次 $k$** 严格最优。在有限区间 $[129, 2^{16}]$ 上对后半部最小代价做动态规划并穷举检验（见 [`tests/bounds_proof.py`](../tests/bounds_proof.py)），唯一全局极大值在 $S_{\mathrm{high}} = 128 + 2^7 = 256$（即 $u_{130}=7,\ u_{131}=\dots=u_{258}=0$）处取得：此时 $R = 2^{20} - 2^8 = \sum_{k=8}^{19} 2^k$ 恰好消去全部低 8 位碎位，贪心拆分还原 $l_i = 20 - u_i$ 即得上述多重集，且：

   $$
   TV_{\max} = 2 \times 2573 - 2 \times 915 - (13 - 12) = \mathbf{3315}
   $$

   （次优解为 $S_{\mathrm{high}} = 384$ 时的 $TV = 3313$。）$\blacksquare$

### 定理 5（Evihcra BZip2 精确上限）

Evihcra 构造了上述最优重集的三种端点变体：`pass`（$6893$ b）、`odd`（$6885$ b）与 `even`（$6889$ b），配对选择器使全部 256 种字节值均精确抵消为同一块长：

- `sym == 0`：$395 + g + 6893g + 12 + 13 = 420 + 6894g$ bits；
- `sym` 为奇数：$395 + g + (6893g - 8) + 20 + 13 = 420 + 6894g$ bits；
- `sym` 为非零偶数：$395 + (g - 1) + (6893g - 4) + 20 + 10 = 420 + 6894g$ bits。

取最大表数 $g = 6$，得 $420 + 6894 \times 6 = 41784\text{ bits} = \mathbf{5223\text{ B/B}}$，故：

$$
\lvert E_{\mathrm{BZip2}}(x) \rvert \le 5223\,n + 14 \implies R_{\max}^{\mathrm{BZip2}} = \mathbf{522300\%}
$$

> **注**：若不要求各字节值严格等长（放弃 $O(1)$ 无读盘规划），奇数 `sym` 直接复用 `pass` 表可省去 `odd` 调平的 8 bits，使单块达 $41792\text{ bits} = 5224\text{ B/B}$（$522400\%$），此为无冗余选择器、无差分抖动规则下 BZip2 单字节块的绝对理论上限。

---

## 5. Bloatli（Brotli / RFC 7932）

对应源码：[`src/core/bloatli.cpp`](../src/core/bloatli.cpp)。

### 定理 6（Bloatli Level 0 精确下限——全项目普通输入全局下确界）

Level 0 采用最大容量 $M = 2^{24} = 16{,}777{,}216$ 字节的紧凑元块，流头 `WBITS = 16`（1 bit），满元块内全部字面量采用 8 位等长码，单满块开销为：

$$
\underbrace{33 + 4 \times (6 - 4)}_{\text{元块头 } 41\text{ b}} + \underbrace{34}_{\text{均长字面量树}} + \underbrace{14}_{\text{单符号命令树}} + \underbrace{10}_{\text{单符号距离树}} + \underbrace{24}_{\text{插入长度附加位}} = 123\text{ bits}
$$

故对任意 $n \ge 1$：

$$
R_{\min}^{\mathrm{Bloatli}} = \left(1 + \frac{123}{8 \cdot 2^{24}}\right) \times 100\% \approx \mathbf{100.0000916\%}
$$

### 定理 7（Bloatli Level 10/11 双边紧上界）

在无填充规则下，每字节独占 1 个元块（固定框架头 33 bits）。复杂前缀树（`HSKIP = 0` 占 2 b；16 个码长 5 占 64 b；2 个重复符长 2 占 6 b；共 72 b 头 + $5\lvert\Sigma\rvert$ b）：

- **字面量路径（任意内容保底 / Level 10）**：字面量树（$72 + 5 \times 256 = 1352$ b）+ 命令树（$72 + 5 \times 704 = 3592$ b）+ 满距离树（`NPOSTFIX=3, NDIRECT=120`，字母表 $16 + 120 + 48 \times 8 = 520$，占 $72 + 5 \times 520 = 2672$ b）+ 两个 15 位执行码（30 b）：

  $$
  B_{\mathrm{lit}} = 33 + 1352 + 3592 + 2672 + 30 = \mathbf{7679\text{ bits/B}} = \mathbf{959.875\text{ B/B}} = \mathbf{95987.5\%}
  $$

- **内置静态词典路径（Level 11 绝对上限）**：186 种字节可通过内置静态词典配合 `OMIT_FIRST_k` / `OMIT_LAST_k`（词长 $4 \sim 10$）单字节引用。取最大窗口 `WBITS = 24`（最大历史窗口 $H_{\max} = 2^{24} - 16 = 16{,}777{,}200$）：
  1. 词长 $4 \sim 10$ 最大桶尺寸为 $2^{11} = 2048$，变换总数 121，故 $\mathrm{word\_id} < 121 \times 2048 = 247{,}808$，距离 $d = H + 1 + \mathrm{word\_id} < 2^{24} + 247{,}793 < 2^{25}$。代入 RFC 7932 后缀距离公式 $\mathrm{adjusted} = \lfloor(d - 121)/8\rfloor + 4$，恒有 $\mathrm{adjusted} < 2^{22}$，且当 $H = H_{\max}$、$\mathrm{word\_id} \ge 104$ 时恰满足 $2^{21} \le \mathrm{adjusted} < 2^{22}$，故距离附加位宽 $w_{\mathrm{dist}} \le \mathbf{20}$ bits 且可达；
  2. 词长 10（`OMIT_FIRST/LAST_9`）对应拷贝长度码 8（表示 $\{10, 11\}$），额外消耗 **1 bit** 拷贝附加位（词长 $4 \sim 9$ 均为 0 附加位）。

  由此得单字节严格上界：

  $$
  B_{\max}^{\mathrm{Bloatli}} = 7679 + 20 + 1 = \mathbf{7700\text{ bits/B}} = \mathbf{962.5\text{ B/B}} = \mathbf{96250\%}
  $$

  综合得大文件渐近区间 $\mathbf{95987.5\%} \le \lim_{n \to \infty} R_{\max}^{\mathrm{Bloatli\text{-}11}}(x) \le \mathbf{96250\%}$（前 $2^{24}$ 字节窗口爬升贡献 $O(1/n)$ 项）。$\blacksquare$

---

## 6. LZMA2 与 XZ

对应源码：[`src/core/codec.cpp`](../src/core/codec.cpp) 中的 `plan_lzma2`、`lzma_chunk` 与 `plan_xz`。

### 定理 8（LZMA2 精确上下限）

- **下限**：最大 $65536$ B 未压缩块（每块 3 B 头）+ 1 B 流结束符 `0x00`：

  $$
  \lvert E_{\mathrm{LZMA2}}(x) \rvert \ge n + 3\left\lceil \frac{n}{65536} \right\rceil + 1 \implies R_{\min}^{\mathrm{LZMA2}} = \left(1 + \frac{3}{65536}\right) \times 100\% \approx \mathbf{100.00458\%}
  $$

- **上限**：每字节 1 个状态重置的 LZMA 编码块（6 B 块头；状态重置后所有概率模型复位为 $1/2$，编码 1 位 `is_match=0` + 8 位字面量共 9 个等概率比特，经范围编码器 5 次移位刷新恒为 6 B，与字节值无关），加末尾 1 B 结束符：

  $$
  \lvert E_{\mathrm{LZMA2}}(x) \rvert \le 12\,n + 1 \implies R_{\max}^{\mathrm{LZMA2}} = \mathbf{1200\%}
  $$

### 定理 9（XZ 多 Stream 精确上下限）

XZ 下限与 LZMA2 相同（$\approx \mathbf{100.00458\%}$）。最大化模式下，XZ 将每字节封装为 1 个独立 SHA-256 Stream：Stream Header (12 B) + 4 过滤器链 Block Header（x86/PowerPC/SPARC 三级 BCJ 各带 4 B `start_offset` + LZMA2 + 显式尺寸 + CRC32，共 32 B）+ 4 字节对齐的 1 字节 LZMA2 数据（$12 + 1 + 3 = 16$ B）+ SHA-256 (32 B) + Index (8 B) + Stream Footer (12 B) $= \mathbf{112\text{ B/B}}$：

$$
\lvert E_{\mathrm{XZ}}(x) \rvert \le 112\,n \implies R_{\max}^{\mathrm{XZ}} = \mathbf{11200\%}
$$

且多 Stream 拼接彻底绕过了单 Stream Index 的 16 GiB 32 位 Backward Size 上限。

---

## 7. 有限长度、多文件容器与 Office 重编码边界

脱离“单文件且 $n \to \infty$”假设后，存在三类边界效应（见 [`src/core/archive.cpp`](../src/core/archive.cpp)）：

1. **小文件（$n = 1$）容器放大**：以 `tar.bz2` 打包 1 字节单文件时，TAR 最小封装为 $512\,(\text{头}) + 512\,(\text{对齐块}) + 1024\,(\text{双全零尾块}) = 2048$ B，再经 BZip2 逐字节膨胀 5223 倍，得 $2048 \times 5223 + 14 = \mathbf{10{,}696{,}718\text{ B}}$，比例高达 **$1{,}069{,}671{,}800\%$**（超千万倍）。
2. **多空目录 / 空文件输入（无上界发散）**：空文件与空目录不增加分母 $n$，但均产生非零容器元数据。包含 1 个 1 字节文件 + $M$ 个空目录时，比例随 $M$ 线性发散至 $+\infty$，仅受工程体积上限 `MaxArchiveSize = INT64_MAX`（$2^{63}-1$ B，约 $9.22 \times 10^{20}\%$）约束。
3. **Office 文档重编码（`docx`/`xlsx`/`pptx`）**：以输入文档的**压缩包体积**而非解压后 XML 体积为分母。对高压缩率原文档可叠加原解压倍数；反之若输入本身已被 Evihcra 膨胀，以低目标重编码时可出现 $R < 100\%$，这是全项目唯一可能低于 $100\%$ 的场景。

---

## 8. 独立复现与验证

运行仓库自带的验证脚本 [`tests/bounds_proof.py`](../tests/bounds_proof.py)，可在临时目录中：

1. 数值复验 BZip2 单表 $TV_{\max} = 3315$（$129 \le S_{\mathrm{high}} \le 2^{16}$ 区间动态规划穷举）及所有 DEFLATE / BZip2 / Bloatli 位长常数；
2. 调用已编译的 `Evihcra` / `evihcra-cli` 实际生成覆盖上述全部上下界与容器边界的代表性归档（包含官方三文件零误差 300%、1 MiB 全零 Bloatli 0 级、DEFLATE/GZIP/LZMA2/XZ/BZip2/Bloatli 11 级上下限、1 B `tar.bz2` 千万倍膨胀、1 B + 1000 空目录 ZIP）；
3. 使用 Python 标准库（`zlib`、`gzip`、`bz2`、`lzma`、`zipfile`、`tarfile`）及内置 Brotli 解码器完成逐字节无损还原校验，并断言实测体积与上述理论公式精确吻合至单字节。

```sh
python3 tests/bounds_proof.py --exe build/native-release/evihcra-cli
```

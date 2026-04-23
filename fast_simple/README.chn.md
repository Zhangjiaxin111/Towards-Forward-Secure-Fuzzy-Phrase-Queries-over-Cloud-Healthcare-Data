# 云医疗数据的前向安全模糊短语查询

一个支持模糊关键词搜索和短语搜索的动态可搜索加密方案，具有前向安全性保证。使用C++、gRPC、PBC（双线性配对密码学）和RocksDB实现。

## 依赖

### 系统库
```bash
sudo apt-get install build-essential flex bison libgmp-dev
```

### PBC双线性配对密码学库
```bash
wget https://crypto.stanford.edu/pbc/files/pbc-0.5.14.tar.gz
tar -xzf pbc-0.5.14.tar.gz && cd pbc-0.5.14
./configure && make && sudo make install && sudo ldconfig
```

### 必需的包
- gRPC (v1.26+)
- Protobuf (v3.9+)
- RocksDB (v6.0+)
- Crypto++ (v8.0+)

## 编译

```bash
cd d:\gprc\fast_simple
make clean
make
```

编译将生成所有实验程序和工具：
- `exp1_index_build_time` - 索引构建性能测试
- `exp2_index_storage` - 索引存储开销评估
- `exp3_trapdoor_generation` - 陷门生成时间
- `exp4_trapdoor_vs_keywords` - 陷门 vs 关键词数量
- `exp5_search_efficiency` - 搜索效率评估
- `exp6_phrase_length` - 性能 vs 短语长度
- `exp7_real_dataset_phrase_length` - 真实数据集短语搜索
- `exp8_search_efficiency_vs_docs` - 搜索时间 vs 文档数量
- `exp9_trapdoor_generation_real_data` - 真实数据陷门生成
- `exp10_trapdoor_vs_keyword_count_real_data` - 真实数据性能
- `rpc_client`、`rpc_server` - gRPC客户端/服务端
- `random_db` - 随机数据库生成器

## 实验

### 实验1：索引构建时间
测量不同文档数量下构建安全索引的时间。

```bash
./exp1_index_build_time /tmp/exp1.cdb 5000 50
```
- 参数1：数据库路径
- 参数2：文档总数
- 参数3：每个文档的关键词数

输出：`exp1_k50_results.txt` 包含详细的时间测试结果

### 实验2：索引存储
评估加密索引的存储开销。

```bash
./exp2_index_storage /tmp/exp2.cdb 1000 50
```

### 实验3：陷门生成
测量不同关键词数量下的陷门生成时间。

```bash
./exp3_trapdoor_generation /tmp/exp3.cdb 1000 50
```

### 实验5：搜索效率
评估搜索性能。

```bash
./exp5_search_efficiency /tmp/exp5.cdb 5000 50
```

### 实验6：短语搜索性能
测试不同短语长度下的搜索性能。

```bash
./exp6_phrase_length /tmp/exp6.cdb 5000 50
```

### 实验7：真实数据集
在真实医疗数据集上进行测试。

```bash
./exp7_real_dataset_phrase_length ./Dataset/1000 50
```

### 其他实验
- `exp8_search_efficiency_vs_docs` - 搜索时间随文档数量的变化
- `exp9_trapdoor_generation_real_data` - 真实数据陷门生成时间
- `exp10_trapdoor_vs_keyword_count_real_data` - 真实数据关键词缩放

## 数据生成

为实验生成随机数据库：
```bash
./random_db /tmp/random.db 1000
```
- 参数1：输出数据库路径
- 参数2：要生成的文档数

## 项目结构

```
├── DistSSE.*.h          # 核心密码学头文件
├── DistSSE.*.cc         # 核心实现文件
├── DistSSE.proto        # gRPC服务定义
├── exp*.cpp             # 实验程序
├── rpc_client.cc        # gRPC客户端实现
├── rpc_server.cc        # gRPC服务端实现
├── Makefile             # 编译配置
├── Dataset/             # 实验数据集
├── pbc.param            # 配对参数
└── README.chn.md        # 本文档
```

## 核心特性

### 1. 前向安全的状态链结构
- 随机状态转换防止旧查询与新更新的链接
- 基于状态链的倒排索引支持高效查询

### 2. 模糊关键词搜索
- 基于通配符的模糊变体生成（编辑距离 ≤ 1）
- 无需显式枚举关键词的高效模糊匹配

### 3. 具有位置验证的短语搜索
- 使用同态加密进行位置加密
- 使用双线性配对进行相邻性验证，不泄露位置信息
- 支持多关键词短语查询

### 4. 动态更新
- 高效的插入和删除操作
- 更新过程中保持前向安全性

## 核心算法

### 更新阶段
```cpp
// 生成包含加密位置的更新陷门
DO计算：
  - t_w = F(k_s, h(w))                    // 关键词标签
  - st_{c+1} = 随机状态                  // 新状态
  - encloc = g^pos * h^r                  // 加密位置
  - e = (st_c || op || encloc || ind) ⊕ H_2(st_{c+1})
```

### 搜索阶段
```cpp
// 为短语搜索生成陷门
DU计算：
  - 为每个关键词生成模糊变体集W_fuzz
  - 生成位置验证分量E(1)和ψ = t^p
  - 生成陷门矩阵U[i][j] = H_1(t_w' || st_i)
```

### 短语验证
```cpp
// 验证相邻位置a和b是否连续
e(E(a-b+1), ψ) == 1  ⟹  位置连续
```

## 性能特性

- **索引构建**：O(Nk(t_F + t_H + t_E))
- **陷门生成**：O(m·L·|W_fuzz|·(t_F + t_H))
- **单关键词搜索**：O(m·L·|W_fuzz|·t_H + q·m·t_P)

其中：
- N = 文档数量
- k = 每个文档的关键词数
- m = 短语长度
- L = 最新状态数量
- q = 候选文档数
- t_H、t_F、t_P、t_E = 操作时间成本

## 测试

运行测试指南进行全面评估：
```bash
cat TESTING_GUIDE.md
```
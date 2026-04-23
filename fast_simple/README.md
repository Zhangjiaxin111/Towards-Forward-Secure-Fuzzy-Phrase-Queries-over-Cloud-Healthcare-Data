# Forward Secure Fuzzy Phrase Search over Cloud Healthcare Data

A dynamic searchable encryption scheme supporting fuzzy keyword search and phrase search with forward security, implemented in C++ using gRPC, PBC (Pairing-Based Cryptography), and RocksDB.

## Dependencies

### System Libraries
```bash
sudo apt-get install build-essential flex bison libgmp-dev
```

### PBC (Pairing-Based Cryptography)
```bash
wget https://crypto.stanford.edu/pbc/files/pbc-0.5.14.tar.gz
tar -xzf pbc-0.5.14.tar.gz && cd pbc-0.5.14
./configure && make && sudo make install && sudo ldconfig
```

### Required Packages
- gRPC (v1.26+)
- Protobuf (v3.9+)
- RocksDB (v6.0+)
- Crypto++ (v8.0+)

## Build

```bash
cd d:\gprc\fast_simple
make clean
make
```

This will compile all experimental programs and tools:
- `exp1_index_build_time` - Index building performance
- `exp2_index_storage` - Index storage overhead
- `exp3_trapdoor_generation` - Trapdoor generation time
- `exp4_trapdoor_vs_keywords` - Trapdoor vs keyword count
- `exp5_search_efficiency` - Search efficiency evaluation
- `exp6_phrase_length` - Performance vs phrase length
- `exp7_real_dataset_phrase_length` - Real dataset phrase search
- `exp8_search_efficiency_vs_docs` - Search time vs document count
- `exp9_trapdoor_generation_real_data` - Real data trapdoor generation
- `exp10_trapdoor_vs_keyword_count_real_data` - Real data performance
- `rpc_client`, `rpc_server` - gRPC client/server
- `random_db` - Random database generator

## Experiments

### Experiment 1: Index Build Time
Measures the time to build the secure index for different document counts.

```bash
./exp1_index_build_time /tmp/exp1.cdb 5000 50
```
- Argument 1: Database path
- Argument 2: Total documents
- Argument 3: Keywords per document

Output: `exp1_k50_results.txt` containing timing results

### Experiment 2: Index Storage
Evaluates storage overhead of encrypted indexes.

```bash
./exp2_index_storage /tmp/exp2.cdb 1000 50
```

### Experiment 3: Trapdoor Generation
Measures trapdoor generation time for different keyword counts.

```bash
./exp3_trapdoor_generation /tmp/exp3.cdb 1000 50
```

### Experiment 5: Search Efficiency
Evaluates search performance.

```bash
./exp5_search_efficiency /tmp/exp5.cdb 5000 50
```

### Experiment 6: Phrase Search Performance
Tests phrase search with varying phrase lengths.

```bash
./exp6_phrase_length /tmp/exp6.cdb 5000 50
```

### Experiment 7: Real Dataset
Tests on real medical dataset.

```bash
./exp7_real_dataset_phrase_length ./Dataset/1000 50
```

### Additional Experiments
- `exp8_search_efficiency_vs_docs` - Search time vs document count
- `exp9_trapdoor_generation_real_data` - Real data trapdoor timing
- `exp10_trapdoor_vs_keyword_count_real_data` - Real data keyword scaling

## Data Generation

Generate random database for experiments:
```bash
./random_db /tmp/random.db 1000
```
- Argument 1: Output database path
- Argument 2: Number of documents to generate

## Project Structure

```
├── DistSSE.*.h          # Core cryptographic headers
├── DistSSE.*.cc         # Core implementation files
├── DistSSE.proto        # gRPC service definition
├── exp*.cpp             # Experimental programs
├── rpc_client.cc        # gRPC client implementation
├── rpc_server.cc        # gRPC server implementation
├── Makefile             # Build configuration
├── Dataset/             # Experimental datasets
├── pbc.param            # Pairing parameters
└── README.md            # This file
```

## Key Features

### 1. Forward Security with State-Chain Structure
- Randomized state transitions prevent linking of old queries to new updates
- State-chain-based inverted index for efficient lookups

### 2. Fuzzy Keyword Search
- Wildcard-based fuzzy variant generation (edit distance ≤ 1)
- Efficient fuzzy matching without explicit keyword enumeration

### 3. Phrase Search with Position Verification
- Homomorphic encryption for position encryption
- Bilinear pairing for contiguity verification without revealing positions
- Support for multi-keyword phrase queries

### 4. Dynamic Updates
- Efficient insertion and deletion operations
- Maintains forward privacy during updates

## Core Algorithms

### Update Phase
```cpp
// Generate update token with encrypted position
DO computes:
  - t_w = F(k_s, h(w))                    // keyword tag
  - st_{c+1} = random state               // new state
  - encloc = g^pos * h^r                  // encrypt position
  - e = (st_c || op || encloc || ind) ⊕ H_2(st_{c+1})
```

### Search Phase
```cpp
// Generate trapdoor for phrase search
DU computes:
  - Fuzzy variant set W_fuzz for each keyword
  - Position verification components E(1) and ψ = t^p
  - Trapdoor matrix U[i][j] = H_1(t_w' || st_i)
```

### Phrase Verification
```cpp
// Verify consecutive positions a and b
e(E(a-b+1), ψ) == 1  ⟹  positions are consecutive
```

## Performance Characteristics

- **Index Building**: O(Nk(t_F + t_H + t_E))
- **Trapdoor Generation**: O(m·L·|W_fuzz|·(t_F + t_H))
- **Single Keyword Search**: O(m·L·|W_fuzz|·t_H + q·m·t_P)

Where:
- N = number of documents
- k = keywords per document
- m = phrase length
- L = number of latest states
- q = candidate documents
- t_H, t_F, t_P, t_E = operation costs

## Testing

Run the testing guide for comprehensive evaluation:
```bash
cat TESTING_GUIDE.md
```

// 使用P3方案加密位置信息
P3PositionEncryption pos_enc;
pos_enc.initialize(p, q);
std::string encrypted_pos = pos_enc.encrypt_position(pos_info);

// 带加密位置信息的更新
client.gen_update_token_p3("1", "keyword", "file_id", pos_info, l, e);

// 验证位置关系
bool consecutive = pos_enc.verify_consecutive_positions(enc1, enc2);

// 搜索结果现在包含加密的位置信息
// 格式：file_id|encrypted_position_info
```

## 安全特性
- **位置隐私保护**：位置信息使用同态加密保护
- **关系验证**：支持在密文状态下验证位置关系
- **短语搜索**：支持基于位置关系的短语搜索
- **前向安全**：每次查询生成不同的搜索令牌

## 短语搜索功能

### 概述
短语搜索允许用户查询包含多个连续关键词的精确短语，例如搜索"heart attack"、"machine learning"等。

### 工作原理
1. **客户端**：为每个关键词生成搜索令牌，并生成C=E(1)和ψ=λ^p用于位置关系验证
2. **服务端**：
   - 为每个关键词收集包含该词的文档和位置信息
   - 找到包含所有关键词的文档交集
   - 使用双线性映射验证位置是否连续（a-b+1=0）
   - 返回包含精确短语的文档

### 使用方法
```cpp
// 创建客户端
Client client(channel, "/tmp/fast.cdb");

// 短语搜索示例
std::vector<std::string> keywords = {"heart", "attack"};
Status status = client.phrase_search(keywords);

// 多关键词短语搜索
std::vector<std::string> phrase = {"machine", "learning", "algorithm"};
status = client.phrase_search(phrase);
```

### 命令行使用
```bash
# 启动服务器
./rpc_server /tmp/fast.sdb /tmp/fast.scadb 1 benchmark_server.out

# 短语搜索（需要在客户端程序中调用phrase_search方法）
# 目前需要修改rpc_client.cc来支持短语搜索参数
```

### 技术细节
- **位置加密**：E(l) = g^l · h^r（G1 元素，基于 PBC ）
- **相邻验证**：对任意相邻位置，计算 E(a-b+1) 并验证 e(E(x), ψ) == 1
- **搜索令牌**：每个关键词独立的(kw, tw, uc)三元组，同时携带 C=E(1)、ψ=λ^p
- **结果过滤**：仅返回包含连续关键词的文档

# use scripts
## Update
```bash
sh ./scripts/clear.sh
sh ./scripts/runserver.sh
sh ./scripts/update_batch.sh
sh ./scripts/update_out.sh
```

## Search
```bash
sh ./scripts/clear.sh
sh ./scripts/runserver.sh
sh ./scripts/search_batch.sh
sh ./scripts/search_out.sh
```


# generate random database

insert directly to database, no RPC latency included

```bash
# path of database, number of keyword-filename pairs
./random_db /tmp/random.sdb 100
```

# Fast_Simple 虚拟机测试指南

## 前提条件检查

在开始测试前，请确认已在 Ubuntu 18.04 虚拟机中安装：
- GCC/G++ 8.3.0
- CMake 3.13+
- RocksDB 5.18.0
- Crypto++ 8.2.0
- gRPC v1.19.0
- Protobuf 3.0.0+
- PBC (Pairing-Based Cryptography) library

## 第一步：验证依赖

```bash
# 检查编译器版本
gcc --version
g++ --version

# 检查cmake版本
cmake --version

# 检查protobuf和grpc插件
protoc --version
which grpc_cpp_plugin

# 检查库文件
ldconfig -p | grep rocksdb
ldconfig -p | grep cryptopp
ldconfig -p | grep grpc
ldconfig -p | grep pbc

# 确认环境变量
echo $PKG_CONFIG_PATH
# 应该包含 /usr/local/lib/pkgconfig
```

## 第二步：设置环境变量

```bash
# 如果需要，设置以下环境变量
export PKG_CONFIG_PATH=/usr/local/lib/pkgconfig:$PKG_CONFIG_PATH
export LD_LIBRARY_PATH=/usr/local/lib:/opt/gcc-8.3.0/lib64:$LD_LIBRARY_PATH
export PATH=/opt/gcc-8.3.0/bin:/opt/cmake-3.13/bin:$PATH

# 建议将这些添加到 ~/.bashrc 中
echo 'export PKG_CONFIG_PATH=/usr/local/lib/pkgconfig:$PKG_CONFIG_PATH' >> ~/.bashrc
echo 'export LD_LIBRARY_PATH=/usr/local/lib:/opt/gcc-8.3.0/lib64:$LD_LIBRARY_PATH' >> ~/.bashrc
echo 'export PATH=/opt/gcc-8.3.0/bin:/opt/cmake-3.13/bin:$PATH' >> ~/.bashrc
source ~/.bashrc
```

## 第三步：编译项目

```bash
# 进入项目目录
cd /path/to/fast_simple

# 清理之前的编译文件（如果有）
make clean

# 编译项目
make

# 如果编译成功，应该生成以下可执行文件：
ls -lh rpc_server rpc_client random_db
```

**常见编译问题：**

1. **缺少 pbc.param 文件**
   - 确保项目根目录有 `pbc.param` 文件
   - 这是 PBC 库的参数文件

2. **找不到库文件**
   ```bash
   sudo ldconfig
   ```

3. **protoc 版本不匹配**
   ```bash
   protoc --version  # 应该是 3.x 版本
   ```

## 第四步：功能测试

### 测试1：基本功能测试

#### 启动服务器（终端1）
```bash
# 清理旧数据
rm -rf /tmp/fast.sdb /tmp/fast.scadb /tmp/fast.cdb

# 启动服务器
# 参数: <数据库路径> <缓存数据库路径> <线程数> <日志文件>
./rpc_server /tmp/fast.sdb /tmp/fast.scadb 1 benchmark_server.out
```

服务器启动后会显示：`Server listening on 0.0.0.0:50051`

#### 运行客户端测试（终端2 - 新开一个终端）

```bash
# 测试1：插入一个关键词-文件名对
./rpc_client /tmp/fast.cdb 1

# 测试2：插入三个关键词-文档对
./rpc_client /tmp/fast.cdb 2

# 测试3：搜索关键词
./rpc_client /tmp/fast.cdb 3
```

### 测试2：批量更新测试

```bash
# 在终端2中运行（确保终端1的服务器在运行）

# 100条记录更新测试
./rpc_client /tmp/fast.cdb 100 keyword_10e2 2 1 benchmark_client_10e2.update.out

# 1000条记录更新测试
./rpc_client /tmp/fast.cdb 1000 keyword_10e3 2 1 benchmark_client_10e3.update.out

# 10000条记录更新测试
./rpc_client /tmp/fast.cdb 10000 keyword_10e4 2 1 benchmark_client_10e4.update.out

# 查看更新日志
cat benchmark_client_10e2.update.out
cat benchmark_client_10e3.update.out
cat benchmark_client_10e4.update.out
```

### 测试3：搜索性能测试

```bash
# 在终端2中运行

# 搜索测试（需要先进行更新）
./rpc_client /tmp/fast.cdb 4 keyword_10e2 3 1 benchmark_client_10e2.search.out
./rpc_client /tmp/fast.cdb 4 keyword_10e3 3 1 benchmark_client_10e3.search.out
./rpc_client /tmp/fast.cdb 4 keyword_10e4 3 1 benchmark_client_10e4.search.out

# 查看搜索日志
cat benchmark_client_10e2.search.out
cat benchmark_client_10e3.search.out
cat benchmark_client_10e4.search.out
```

### 测试4：随机数据库生成测试

```bash
# 停止服务器（Ctrl+C 终端1）

# 生成随机数据库（直接写入，不通过RPC）
# 参数: <数据库路径> <关键词-文件名对数量>
./random_db /tmp/random.sdb 100

# 使用随机数据库启动服务器
./rpc_server /tmp/random.sdb /tmp/random.scadb 1 benchmark_server.out

# 然后可以使用客户端搜索随机数据
```

## 第五步：使用脚本自动化测试

### 更新测试完整流程

```bash
# 清理环境
sh ./scripts/clear.sh

# 在后台启动服务器
sh ./scripts/runserver.sh &

# 等待服务器启动（约2秒）
sleep 2

# 运行批量更新测试
sh ./scripts/update_batch.sh

# 查看更新测试结果
sh ./scripts/update_out.sh

# 停止服务器
pkill rpc_server
```

### 搜索测试完整流程

```bash
# 清理环境
sh ./scripts/clear.sh

# 在后台启动服务器
sh ./scripts/runserver.sh &

# 等待服务器启动
sleep 2

# 先进行一些更新操作（搜索需要有数据）
./rpc_client /tmp/fast.cdb 1000 keyword_test 2 1 test.out

# 运行批量搜索测试
sh ./scripts/search_batch.sh

# 查看搜索测试结果
sh ./scripts/search_out.sh

# 停止服务器
pkill rpc_server
```

## 第六步：位置加密和短语搜索测试

### 测试P3位置加密

```bash
# 如果编译时生成了测试程序
./test_p3_position

# 测试短语搜索
./test_phrase_search

# 测试自定义短语
./test_custom_phrase
```

## 第七步：查看测试结果

```bash
# 查看服务器日志
cat benchmark_server.out

# 查看客户端日志
cat benchmark_client_*.out

# 查看数据库内容（使用RocksDB工具）
# 如果安装了ldb工具
ldb --db=/tmp/fast.sdb scan

# 检查数据库大小
du -sh /tmp/fast.sdb /tmp/fast.scadb /tmp/fast.cdb
```

## 常见问题排查

### 1. 服务器无法启动

```bash
# 检查端口是否被占用
netstat -tuln | grep 50051

# 如果被占用，杀死占用进程
sudo lsof -ti:50051 | xargs kill -9

# 检查日志文件权限
ls -l benchmark_server.out
```

### 2. 客户端连接失败

```bash
# 检查服务器是否在运行
ps aux | grep rpc_server

# 检查防火墙
sudo ufw status

# 测试本地连接
telnet localhost 50051
```

### 3. 编译错误

```bash
# 找不到库
sudo ldconfig
ldconfig -p | grep <库名>

# 重新安装grpc
cd /path/to/grpc
sudo make install

# 检查pkg-config
pkg-config --cflags --libs grpc++
```

### 4. 内存不足

```bash
# 检查内存使用
free -h

# 如果虚拟机内存不足，请增加到至少8GB
# 在VMware/VirtualBox中关闭虚拟机，调整内存设置
```

### 5. 权限问题

```bash
# 给予脚本执行权限
chmod +x ./scripts/*.sh

# 给予可执行文件权限
chmod +x rpc_server rpc_client random_db
```

## 性能基准参考

在正确配置的 Ubuntu 18.04 虚拟机（8GB内存，4核CPU）上：

- **更新操作**：
  - 100条记录：< 1秒
  - 1000条记录：< 5秒
  - 10000条记录：< 30秒

- **搜索操作**：
  - 单关键词搜索：< 100ms
  - 短语搜索：< 500ms

- **数据库大小**：
  - 10000条记录约占用：50-100MB

## 成功标志

测试成功的标志：
1. ✅ 编译无错误，生成所有可执行文件
2. ✅ 服务器成功启动并监听端口50051
3. ✅ 客户端能够连接服务器并执行操作
4. ✅ 更新和搜索操作返回正确结果
5. ✅ 日志文件正常生成并包含性能数据
6. ✅ 数据库文件正常创建和读写

## 完整测试脚本

保存以下内容为 `full_test.sh`：

```bash
#!/bin/bash

echo "====== Fast_Simple 完整测试脚本 ======"
echo

# 设置环境变量
export PKG_CONFIG_PATH=/usr/local/lib/pkgconfig:$PKG_CONFIG_PATH
export LD_LIBRARY_PATH=/usr/local/lib:/opt/gcc-8.3.0/lib64:$LD_LIBRARY_PATH
export PATH=/opt/gcc-8.3.0/bin:/opt/cmake-3.13/bin:$PATH

echo "步骤1: 检查依赖..."
echo "GCC版本: $(gcc --version | head -n1)"
echo "Protoc版本: $(protoc --version)"
echo

echo "步骤2: 清理旧文件..."
make clean
rm -rf /tmp/fast.* /tmp/random.* benchmark*.out
echo

echo "步骤3: 编译项目..."
if make; then
    echo "✅ 编译成功"
else
    echo "❌ 编译失败"
    exit 1
fi
echo

echo "步骤4: 启动服务器..."
./rpc_server /tmp/fast.sdb /tmp/fast.scadb 1 benchmark_server.out &
SERVER_PID=$!
sleep 3

if ps -p $SERVER_PID > /dev/null; then
    echo "✅ 服务器启动成功 (PID: $SERVER_PID)"
else
    echo "❌ 服务器启动失败"
    exit 1
fi
echo

echo "步骤5: 运行基本功能测试..."
./rpc_client /tmp/fast.cdb 1
./rpc_client /tmp/fast.cdb 2
./rpc_client /tmp/fast.cdb 3
echo "✅ 基本功能测试完成"
echo

echo "步骤6: 运行批量更新测试..."
./rpc_client /tmp/fast.cdb 100 keyword_10e2 2 1 benchmark_client_10e2.update.out
echo "✅ 更新100条记录完成"
echo

echo "步骤7: 运行搜索测试..."
./rpc_client /tmp/fast.cdb 4 keyword_10e2 3 1 benchmark_client_10e2.search.out
echo "✅ 搜索测试完成"
echo

echo "步骤8: 停止服务器..."
kill $SERVER_PID
wait $SERVER_PID 2>/dev/null
echo "✅ 服务器已停止"
echo

echo "====== 测试完成 ======"
echo "查看结果："
echo "  服务器日志: cat benchmark_server.out"
echo "  客户端日志: cat benchmark_client_10e2.update.out"
echo "  搜索日志: cat benchmark_client_10e2.search.out"
echo "  数据库大小: du -sh /tmp/fast.*"
```

运行完整测试：
```bash
chmod +x full_test.sh
./full_test.sh
```

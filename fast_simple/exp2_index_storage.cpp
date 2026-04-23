#include "DistSSE.client.h"
#include <iostream>
#include <fstream>
#include <chrono>
#include <random>
#include <iomanip>
#include <thread>
#include <cmath>
#include <sys/stat.h>
#include <dirent.h>

using namespace DistSSE;
using namespace std::chrono;

// 生成随机关键词
std::string generate_random_keyword(int length = 6) {
    static std::random_device rd;
    static std::mt19937 gen(rd());
    static std::uniform_int_distribution<> dis('a', 'z');
    
    std::string keyword;
    for (int i = 0; i < length; i++) {
        keyword += static_cast<char>(dis(gen));
    }
    return keyword;
}

// 递归计算目录大小（字节）
long long get_directory_size(const std::string& path) {
    long long total_size = 0;
    struct stat st;
    
    DIR* dir = opendir(path.c_str());
    if (!dir) {
        return 0;
    }
    
    struct dirent* entry;
    while ((entry = readdir(dir)) != nullptr) {
        std::string name = entry->d_name;
        if (name == "." || name == "..") {
            continue;
        }
        
        std::string full_path = path + "/" + name;
        if (stat(full_path.c_str(), &st) == 0) {
            if (S_ISDIR(st.st_mode)) {
                // 递归计算子目录
                total_size += get_directory_size(full_path);
            } else {
                // 累加文件大小
                total_size += st.st_size;
            }
        }
    }
    
    closedir(dir);
    return total_size;
}

// 获取三个数据库的总存储大小（MB）
double get_database_storage_mb() {
    long long sdb_size = get_directory_size("/tmp/fast.sdb");
    long long scadb_size = get_directory_size("/tmp/fast.scadb");
    long long cdb_size = get_directory_size("/tmp/fast.cdb");
    
    long long total_bytes = sdb_size + scadb_size + cdb_size;
    return total_bytes / (1024.0 * 1024.0);  // 转换为MB
}

// 单次实验运行
void run_experiment(Client& client, int total_keywords, 
                    std::vector<int>& checkpoints, std::vector<double>& storage_sizes) {
    
    int checkpoint_idx = 0;
    int current_checkpoint = checkpoints[checkpoint_idx];
    
    std::cout << "\n开始插入关键词..." << std::endl;
    
    int success_count = 0;
    int fail_count = 0;
    
    for (int kw_id = 1; kw_id <= total_keywords; kw_id++) {
        std::string keyword = generate_random_keyword(8);  // 使用8字母关键词增加唯一性
        std::string doc_name = "doc_kw_" + std::to_string(kw_id);
        
        // 插入关键词（位置信息：位置1，文档ID=kw_id）
        grpc::Status status = client.fuzzy_update("1", keyword, doc_name, PositionInfo(1, kw_id));
        if (!status.ok()) {
            fail_count++;
            if (fail_count <= 5) {  // 只显示前5个错误
                std::cerr << "Update failed at keyword " << kw_id << ": " 
                          << status.error_message() << std::endl;
            }
        } else {
            success_count++;
        }
        
        // 每1000个关键词显示进度
        if (kw_id % 1000 == 0) {
            std::cout << "  已插入 " << kw_id << " 个关键词 (成功:" 
                      << success_count << ", 失败:" << fail_count << ")" << std::endl;
        }
        
        // 每100个关键词等待一次，避免积压
        if (kw_id % 100 == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(10));
        }
        
        // 检查是否到达检查点
        if (kw_id == current_checkpoint) {
            // 等待服务器完成写入和RocksDB后台压缩（关键！）
            std::cout << "  等待RocksDB刷盘和压缩..." << std::flush;
            std::this_thread::sleep_for(std::chrono::seconds(3));
            
            // 多次测量取稳定值（等待压缩完成）
            double prev_size = 0;
            double storage_mb = 0;
            int stable_count = 0;
            for (int i = 0; i < 10; i++) {
                storage_mb = get_database_storage_mb();
                if (std::abs(storage_mb - prev_size) < 0.01) {  // 变化小于10KB
                    stable_count++;
                    if (stable_count >= 3) {  // 连续3次稳定
                        break;
                    }
                } else {
                    stable_count = 0;
                }
                prev_size = storage_mb;
                std::this_thread::sleep_for(std::chrono::milliseconds(500));
            }
            storage_sizes.push_back(storage_mb);
            
            std::cout << " 完成" << std::endl;
            std::cout << "  [Checkpoint] " << kw_id << " keywords, "
                      << "Storage: " << std::fixed << std::setprecision(2) 
                      << storage_mb << " MB" << std::endl;
            
            checkpoint_idx++;
            if (checkpoint_idx < checkpoints.size()) {
                current_checkpoint = checkpoints[checkpoint_idx];
            }
        }
    }
    
    std::cout << "\n插入完成！总计: 成功 " << success_count 
              << ", 失败 " << fail_count << std::endl;
}

int main(int argc, char* argv[]) {
    if (argc != 3) {
        std::cerr << "Usage: " << argv[0] << " <db_path> <total_keywords>" << std::endl;
        std::cerr << "Example: " << argv[0] << " /tmp/exp2.cdb 10000" << std::endl;
        return 1;
    }
    
    std::string db_path = argv[1];
    int total_keywords = std::stoi(argv[2]);
    
    std::cout << "========================================" << std::endl;
    std::cout << "Experiment 2: Index Storage Overhead vs Keyword Count" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Total Keywords: " << total_keywords << std::endl;
    std::cout << "\n!!! 重要提示 !!!" << std::endl;
    std::cout << "运行前请确保：" << std::endl;
    std::cout << "1. 已停止旧的 rpc_server (Ctrl+C)" << std::endl;
    std::cout << "2. 已删除旧数据库: rm -rf /tmp/fast.sdb /tmp/fast.scadb /tmp/fast.cdb" << std::endl;
    std::cout << "3. 已重新启动 rpc_server: ./rpc_server /tmp/fast.sdb /tmp/fast.scadb 1 exp2_server.out" << std::endl;
    std::cout << "\n按回车键开始实验..." << std::endl;
    std::cin.get();
    std::cout << "========================================" << std::endl;
    
    // 定义检查点（每1000个关键词）
    std::vector<int> checkpoints;
    for (int i = 1000; i <= total_keywords; i += 1000) {
        checkpoints.push_back(i);
    }
    
    // 连接到服务器
    auto channel = grpc::CreateChannel("localhost:50051", grpc::InsecureChannelCredentials());
    Client client(channel, db_path);
    
    std::vector<double> storage_sizes;
    run_experiment(client, total_keywords, checkpoints, storage_sizes);
    
    // 输出结果
    std::cout << "\n========================================" << std::endl;
    std::cout << "Experiment Results:" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Keywords\tStorage (MB)\tPer Keyword (KB)" << std::endl;
    std::cout << "----------------------------------------------------" << std::endl;
    
    std::ofstream outfile("exp2_storage_results.txt");
    outfile << "# Experiment 2: Index Storage Overhead" << std::endl;
    outfile << "# Total Keywords: " << total_keywords << std::endl;
    outfile << "Keywords\tStorage(MB)\tPerKeyword(KB)" << std::endl;
    
    for (size_t i = 0; i < checkpoints.size(); i++) {
        double storage_mb = storage_sizes[i];
        double per_keyword_kb = (storage_mb * 1024.0) / checkpoints[i];
        
        std::cout << checkpoints[i] << "\t\t" 
                  << std::fixed << std::setprecision(2) << storage_mb << "\t\t"
                  << std::setprecision(2) << per_keyword_kb << std::endl;
        
        outfile << checkpoints[i] << "\t" << storage_mb << "\t" << per_keyword_kb << std::endl;
    }
    
    outfile.close();
    std::cout << "\nResults saved to: exp2_storage_results.txt" << std::endl;
    std::cout << "Final Storage: " << std::fixed << std::setprecision(2) 
              << storage_sizes.back() << " MB" << std::endl;
    std::cout << "========================================" << std::endl;
    
    return 0;
}

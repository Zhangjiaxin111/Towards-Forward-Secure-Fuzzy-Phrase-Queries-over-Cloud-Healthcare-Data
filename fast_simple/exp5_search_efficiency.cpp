#include "DistSSE.client.h"
#include <iostream>
#include <fstream>
#include <chrono>
#include <random>
#include <iomanip>
#include <vector>
#include <string>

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

int main() {
    std::cout << "========================================" << std::endl;
    std::cout << "Experiment 5: Search Efficiency vs Document Count" << std::endl;
    std::cout << "========================================" << std::endl;
    
    // 用户输入文档库规模
    int doc_count;
    std::cout << "\n请输入文档库规模 (建议: 500, 1000, 1500, ..., 5000): ";
    std::cin >> doc_count;
    std::cin.ignore(); // 清除换行符
    
    std::cout << "\n!!! 重要提示 !!!" << std::endl;
    std::cout << "运行前请确保：" << std::endl;
    std::cout << "1. 已删除旧数据库: rm -rf /tmp/fast.sdb /tmp/fast.scadb /tmp/fast.cdb" << std::endl;
    std::cout << "2. rpc_server 正在运行: ./rpc_server /tmp/fast.sdb /tmp/fast.scadb 1 exp5_server.out" << std::endl;
    std::cout << "\n按回车键开始实验..." << std::endl;
    std::cin.get();
    std::cout << "========================================" << std::endl;
    
    // 连接服务器，设置更大的消息限制（1536MB = 1.5GB）
    grpc::ChannelArguments channel_args;
    channel_args.SetMaxReceiveMessageSize(1536 * 1024 * 1024);
    channel_args.SetMaxSendMessageSize(1536 * 1024 * 1024);
    
    auto channel = grpc::CreateCustomChannel("localhost:50051", 
                                             grpc::InsecureChannelCredentials(),
                                             channel_args);
    Client client(channel, "/tmp/exp5.cdb");
    
    // 固定的目标关键词（用于搜索）
    const std::string target_kw1 = "target_alpha";
    const std::string target_kw2 = "target_beta";
    
    // ========================================
    // 阶段1：插入文档
    // ========================================
    std::cout << "\n[阶段1] 插入 " << doc_count << " 个文档..." << std::endl;
    std::cout << "每个文档包含100个关键词，其中2个固定关键词连续出现" << std::endl;
    
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> pos_dist(0, 98); // 2个连续关键词的起始位置：0-98
    
    for (int doc_id = 1; doc_id <= doc_count; doc_id++) {
        std::string doc_name = "doc_" + std::to_string(doc_id);
        
        // 生成100个关键词
        std::vector<std::string> keywords(100);
        for (int i = 0; i < 100; i++) {
            keywords[i] = generate_random_keyword(7);
        }
        
        // 随机选择一个位置插入2个连续的固定关键词
        int insert_pos = pos_dist(gen);
        keywords[insert_pos] = target_kw1;
        keywords[insert_pos + 1] = target_kw2;
        
        // 插入文档中的所有关键词
        for (int pos = 0; pos < 100; pos++) {
            grpc::Status status = client.fuzzy_update("1", keywords[pos], doc_name, 
                                                      PositionInfo(pos + 1, doc_id));
            if (!status.ok()) {
                std::cerr << "插入失败 at doc " << doc_id << ", keyword " << keywords[pos] 
                          << ": " << status.error_message() << std::endl;
            }
        }
        
        // 每100个文档显示进度
        if (doc_id % 100 == 0 || doc_id == doc_count) {
            std::cout << "  已插入 " << doc_id << "/" << doc_count << " 个文档" << std::endl;
        }
    }
    
    std::cout << "文档插入完成！等待服务器处理..." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(3));
    
    // *** 手动触发数据库完全压缩，消除LSM树的随机性 ***
    std::cout << "触发数据库完全压缩（消除性能波动）..." << std::endl;
    grpc::Status compact_status = client.trigger_compaction();
    if (!compact_status.ok()) {
        std::cerr << "警告：数据库压缩失败，可能影响性能稳定性" << std::endl;
    }
    std::cout << "压缩完成，数据库处于最优状态" << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(1));
    
    // *** 诊断输出：客户端状态数量 L ***
    size_t L = client.getStateCount();
    std::cout << "\n[诊断] 客户端状态数量 L = " << L << std::endl;
    std::cout << "理论上应该接近: " << (doc_count * 100) << " (文档数 × 每文档关键词数)" << std::endl;
    std::cout << "实际 L 值决定搜索复杂度 O(m·L·|W_fuzz|)" << std::endl;
    
    // ========================================
    // 阶段2：测试单关键字搜索（模式1）
    // ========================================
    std::cout << "\n[阶段2] 测试模式1：单关键字搜索 (l=1)" << std::endl;
    std::cout << "搜索关键词: \"" << target_kw1 << "\"" << std::endl;
    std::cout << "重复次数: 5次" << std::endl;
    
    const int num_trials = 5;
    double total_time_mode1 = 0.0;
    
    for (int trial = 0; trial < num_trials; trial++) {
        auto start = high_resolution_clock::now();
        
        // 调用单关键字搜索
        grpc::Status status = client.fuzzy_search(target_kw1);
        
        auto end = high_resolution_clock::now();
        double elapsed = duration_cast<milliseconds>(end - start).count();
        
        if (!status.ok()) {
            std::cerr << "搜索失败 (trial " << (trial+1) << "): " 
                      << status.error_message() << std::endl;
        } else {
            std::cout << "  Trial " << (trial+1) << ": " << std::fixed 
                      << std::setprecision(2) << elapsed << " ms" << std::endl;
            total_time_mode1 += elapsed;
        }
        
        // 等待一小段时间避免缓存影响
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    
    double avg_time_mode1 = total_time_mode1 / num_trials;
    std::cout << "模式1 平均搜索时间: " << std::fixed << std::setprecision(2) 
              << avg_time_mode1 << " ms" << std::endl;
    
    // ========================================
    // 阶段3：测试短语搜索（模式2）
    // ========================================
    std::cout << "\n[阶段3] 测试模式2：短语搜索 (l=2)" << std::endl;
    std::cout << "搜索短语: \"" << target_kw1 << " " << target_kw2 << "\"" << std::endl;
    std::cout << "重复次数: 5次" << std::endl;
    
    double total_time_mode2 = 0.0;
    
    // 构建短语（两个关键词）
    std::vector<std::string> phrase = {target_kw1, target_kw2};
    
    for (int trial = 0; trial < num_trials; trial++) {
        auto start = high_resolution_clock::now();
        
        // 调用短语搜索
        grpc::Status status = client.fuzzy_phrase_search(phrase);
        
        auto end = high_resolution_clock::now();
        double elapsed = duration_cast<milliseconds>(end - start).count();
        
        if (!status.ok()) {
            std::cerr << "搜索失败 (trial " << (trial+1) << "): " 
                      << status.error_message() << std::endl;
        } else {
            std::cout << "  Trial " << (trial+1) << ": " << std::fixed 
                      << std::setprecision(2) << elapsed << " ms" << std::endl;
            total_time_mode2 += elapsed;
        }
        
        // 等待一小段时间避免缓存影响
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    
    double avg_time_mode2 = total_time_mode2 / num_trials;
    std::cout << "模式2 平均搜索时间: " << std::fixed << std::setprecision(2) 
              << avg_time_mode2 << " ms" << std::endl;
    
    // ========================================
    // 输出结果
    // ========================================
    std::cout << "\n========================================" << std::endl;
    std::cout << "实验结果总结" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "文档库规模: " << doc_count << std::endl;
    std::cout << "客户端状态数 L: " << L << std::endl;
    std::cout << "模式1 (单关键字): " << std::fixed << std::setprecision(2) 
              << avg_time_mode1 << " ms" << std::endl;
    std::cout << "模式2 (短语查询): " << std::fixed << std::setprecision(2) 
              << avg_time_mode2 << " ms" << std::endl;
    std::cout << "========================================" << std::endl;
    
    // 保存结果到文件
    std::ofstream outfile("exp5_search_results.txt", std::ios::app);
    outfile << doc_count << "\t" << L << "\t"
            << std::fixed << std::setprecision(2) << avg_time_mode1 << "\t" 
            << avg_time_mode2 << std::endl;
    outfile.close();
    
    std::cout << "\n结果已追加到: exp5_search_results.txt" << std::endl;
    std::cout << "\n下一步操作：" << std::endl;
    std::cout << "1. 停止 rpc_server (Ctrl+C)" << std::endl;
    std::cout << "2. 删除数据库: rm -rf /tmp/fast.sdb /tmp/fast.scadb /tmp/fast.cdb /tmp/exp5.cdb" << std::endl;
    std::cout << "3. 重新启动 rpc_server" << std::endl;
    std::cout << "4. 运行程序并输入新的文档库规模" << std::endl;
    std::cout << "========================================" << std::endl;
    
    return 0;
}

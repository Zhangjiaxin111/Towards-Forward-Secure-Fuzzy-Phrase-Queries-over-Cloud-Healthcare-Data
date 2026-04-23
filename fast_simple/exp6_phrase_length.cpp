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
std::string generate_random_keyword(int length = 7) {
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
    std::cout << "Experiment 6: Search Time vs Phrase Length" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "\n!!! 重要提示 !!!" << std::endl;
    std::cout << "运行前请确保：" << std::endl;
    std::cout << "1. 已删除旧数据库: rm -rf /tmp/fast.sdb /tmp/fast.scadb /tmp/fast.cdb" << std::endl;
    std::cout << "2. rpc_server 正在运行: ./rpc_server /tmp/fast.sdb /tmp/fast.scadb 1 exp6_server.out" << std::endl;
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
    Client client(channel, "/tmp/exp6.cdb");
    
    // 选择文档数量
    int doc_count;
    std::cout << "\n请选择要插入的文档数量：" << std::endl;
    std::cout << "1. 3000个文档" << std::endl;
    std::cout << "2. 6000个文档" << std::endl;
    std::cout << "3. 10000个文档" << std::endl;
    std::cout << "请输入选择 (1/2/3): ";
    
    int choice;
    std::cin >> choice;
    std::cin.ignore();  // 清除输入缓冲中的换行符
    
    switch (choice) {
        case 1:
            doc_count = 3000;
            break;
        case 2:
            doc_count = 6000;
            break;
        case 3:
            doc_count = 10000;
            break;
        default:
            std::cerr << "无效选择，默认使用10000个文档" << std::endl;
            doc_count = 10000;
    }
    
    std::cout << "\n已选择：" << doc_count << " 个文档" << std::endl;
    std::cout << "按回车键继续..." << std::endl;
    std::cin.get();
    std::cout << std::endl;
    
    // 固定的5个关键词（医学短语）
    const std::vector<std::string> fixed_keywords = {
        "injury", "of", "pulmonary", "blood", "vessel"
    };
    
    const int total_keywords_per_doc = 10;
    
    // ========================================
    // 阶段1：插入10000个文档
    // ========================================
    std::cout << "\n[阶段1] 插入 " << doc_count << " 个文档..." << std::endl;
    std::cout << "每个文档包含10个关键词：5个固定词组（连续） + 5个随机关键词" << std::endl;
    
    std::random_device rd;
    std::mt19937 gen(rd());
    std::uniform_int_distribution<> pos_dist(0, 5); // 5个连续关键词的起始位置：0-5
    
    for (int doc_id = 1; doc_id <= doc_count; doc_id++) {
        std::string doc_name = "doc_" + std::to_string(doc_id);
        
        // 生成10个关键词
        std::vector<std::string> keywords(total_keywords_per_doc);
        
        // 先填充随机关键词
        for (int i = 0; i < total_keywords_per_doc; i++) {
            keywords[i] = generate_random_keyword(7);
        }
        
        // 随机选择一个位置插入5个连续的固定关键词
        int insert_pos = pos_dist(gen);
        for (int i = 0; i < 5; i++) {
            keywords[insert_pos + i] = fixed_keywords[i];
        }
        
        // 插入文档中的所有关键词
        for (int pos = 0; pos < total_keywords_per_doc; pos++) {
            grpc::Status status = client.fuzzy_update("1", keywords[pos], doc_name, 
                                                      PositionInfo(pos + 1, doc_id));
            if (!status.ok()) {
                std::cerr << "插入失败 at doc " << doc_id << ", pos " << pos 
                          << ": " << status.error_message() << std::endl;
            }
        }
        
        // 每100个文档显示进度
        if (doc_id % 1000 == 0 || doc_id == doc_count) {
            std::cout << "  已插入 " << doc_id << "/" << doc_count << " 个文档" << std::endl;
        }
    }
    
    std::cout << "文档插入完成！等待服务器处理..." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(2));
    
    // ========================================
    // 预热阶段：执行几次查询预热缓存
    // ========================================
    std::cout << "\n[预热阶段] 执行预热查询以加载RocksDB缓存..." << std::endl;
    for (int i = 0; i < 3; i++) {
        client.fuzzy_search("injury");
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    std::cout << "预热完成！" << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(1));
    
    // ========================================
    // 阶段2：测试不同词组长度的搜索时间
    // ========================================
    std::cout << "\n[阶段2] 测试不同词组长度的搜索时间" << std::endl;
    std::cout << "每个词组长度重复5次测试" << std::endl;
    std::cout << "========================================" << std::endl;
    
    const int num_trials = 5;
    
    // 定义5种测试查询
    struct TestQuery {
        int length;
        std::vector<std::string> keywords;
        std::string description;
    };
    
    std::vector<TestQuery> queries = {
        {1, {"injury"}, "单关键字（无位置验证）"},
        {2, {"injury", "of"}, "短语查询"},
        {3, {"pulmonary", "blood", "vessel"}, "短语查询"},
        {4, {"injury", "of", "pulmonary", "blood"}, "短语查询"},
        {5, {"injury", "of", "pulmonary", "blood", "vessel"}, "短语查询"}
    };
    
    std::ofstream outfile("exp6_phrase_length_results.txt");
    outfile << "# Experiment 6: Search Time vs Phrase Length" << std::endl;
    outfile << "# Document count: " << doc_count << std::endl;
    outfile << "# Trials per length: " << num_trials << std::endl;
    outfile << "PhraseLength\tAvgTime(ms)\tStdDev(ms)" << std::endl;
    
    std::cout << "\n词组长度\t查询内容\t\t\t平均时间(ms)\t标准差(ms)" << std::endl;
    std::cout << "------------------------------------------------------------------------" << std::endl;
    
    for (const auto& query : queries) {
        std::cout << "\n测试词组长度 " << query.length << ": " << query.description << std::endl;
        std::cout << "查询: ";
        for (size_t i = 0; i < query.keywords.size(); i++) {
            std::cout << query.keywords[i];
            if (i < query.keywords.size() - 1) std::cout << " ";
        }
        std::cout << std::endl;
        
        std::vector<double> times;
        
        for (int trial = 0; trial < num_trials; trial++) {
            auto start = high_resolution_clock::now();
            
            grpc::Status status;
            if (query.length == 1) {
                // 单关键字搜索
                status = client.fuzzy_search(query.keywords[0]);
            } else {
                // 短语搜索
                status = client.fuzzy_phrase_search(query.keywords);
            }
            
            auto end = high_resolution_clock::now();
            double elapsed = duration_cast<milliseconds>(end - start).count();
            
            if (!status.ok()) {
                std::cerr << "  Trial " << (trial+1) << " 失败: " 
                          << status.error_message() << std::endl;
            } else {
                times.push_back(elapsed);
                std::cout << "  Trial " << (trial+1) << ": " << std::fixed 
                          << std::setprecision(2) << elapsed << " ms" << std::endl;
            }
            
            // 等待一小段时间避免缓存影响
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
        }
        
        // 计算平均值和标准差
        if (!times.empty()) {
            double sum = 0.0;
            for (double t : times) {
                sum += t;
            }
            double avg = sum / times.size();
            
            double var_sum = 0.0;
            for (double t : times) {
                double diff = t - avg;
                var_sum += diff * diff;
            }
            double std_dev = std::sqrt(var_sum / times.size());
            
            std::cout << "\n词组长度 " << query.length << " 平均: " 
                      << std::fixed << std::setprecision(2) << avg 
                      << " ms, 标准差: " << std_dev << " ms" << std::endl;
            
            outfile << query.length << "\t" << avg << "\t" << std_dev << std::endl;
        }
        
        std::cout << "----------------------------------------" << std::endl;
    }
    
    outfile.close();
    
    // ========================================
    // 输出总结
    // ========================================
    std::cout << "\n========================================" << std::endl;
    std::cout << "实验完成！" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "结果已保存到: exp6_phrase_length_results.txt" << std::endl;
    std::cout << "\n说明：" << std::endl;
    std::cout << "- 词组长度=1: 单关键字搜索，无位置验证" << std::endl;
    std::cout << "- 词组长度=2-5: 短语搜索，需要位置验证" << std::endl;
    std::cout << "- 预期：词组长度越长，位置验证开销越大" << std::endl;
    std::cout << "========================================" << std::endl;
    
    return 0;
}

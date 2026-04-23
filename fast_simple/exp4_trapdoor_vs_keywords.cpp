#include "DistSSE.client.h"
#include "DistSSE.Util.h"
#include "DistSSE.fuzzy.h"
#include "DistSSE.position_encryption.h"
#include <iostream>
#include <fstream>
#include <chrono>
#include <random>
#include <iomanip>
#include <vector>
#include <string>
#include <set>

using namespace DistSSE;
using namespace std::chrono;

// 声明 gen_enc_token 函数
namespace DistSSE {
    std::string gen_enc_token(const std::string token);
}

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

// 生成加密 token 的包装函数
std::string gen_enc_token_wrapper(const std::string& keyword) {
    return DistSSE::gen_enc_token(keyword);
}

int main() {
    std::cout << "========================================" << std::endl;
    std::cout << "Experiment 4: Trapdoor Time vs Keyword Count" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "\n!!! 重要提示 !!!" << std::endl;
    std::cout << "运行前请确保：" << std::endl;
    std::cout << "1. 已删除旧数据库: rm -rf /tmp/fast.sdb /tmp/fast.scadb /tmp/fast.cdb" << std::endl;
    std::cout << "2. rpc_server 正在运行: ./rpc_server /tmp/fast.sdb /tmp/fast.scadb 1 exp4_server.out" << std::endl;
    std::cout << "\n按回车键开始实验..." << std::endl;
    std::cin.get();
    std::cout << "========================================" << std::endl;
    
    // 连接服务器
    auto channel = grpc::CreateChannel("localhost:50051", grpc::InsecureChannelCredentials());
    Client client(channel, "/tmp/exp4.cdb");
    
    // 初始化 P3 位置加密
    P3PositionEncryption pos_enc;
    CryptoPP::Integer p(1009);
    CryptoPP::Integer q(1013);
    pos_enc.initialize(p, q);
    
    const int total_keywords = 5000;
    const int checkpoint_interval = 500;
    const int phrase_len = 3;  // 固定词组长度为3
    
    std::cout << "\n实验参数：" << std::endl;
    std::cout << "- 固定词组长度: " << phrase_len << std::endl;
    std::cout << "- 关键词数量范围: 500 - " << total_keywords << std::endl;
    std::cout << "- 检查点间隔: " << checkpoint_interval << std::endl;
    
    // ========================================
    // Part 1: E(1) 和 t^p 生成时间测试（固定）
    // ========================================
    std::cout << "\n[Part 1] 测试 E(1) 和 t^p 生成时间..." << std::endl;
    
    int num_iterations = 100;
    double total_time_part1 = 0.0;
    
    for (int iter = 0; iter < num_iterations; iter++) {
        auto start = high_resolution_clock::now();
        std::string enc_one = pos_enc.encrypt_position(PositionInfo(1, 0));
        std::string lambda_p = pos_enc.generate_lambda_p_bytes();
        auto end = high_resolution_clock::now();
        double elapsed = duration_cast<microseconds>(end - start).count() / 1000.0;
        total_time_part1 += elapsed;
    }
    
    double avg_time_part1 = total_time_part1 / num_iterations;
    std::cout << "Part 1 平均时间: " << std::fixed << std::setprecision(3) 
              << avg_time_part1 << " ms" << std::endl;
    
    // ========================================
    // 准备阶段：逐步插入关键词并测量陷门生成时间
    // ========================================
    std::cout << "\n[主实验] 逐步插入关键词并测量陷门生成时间..." << std::endl;
    std::cout << "（这将需要较长时间，请耐心等待）" << std::endl;
    
    std::vector<std::string> base_keywords;
    std::vector<int> checkpoints;
    std::vector<double> part2_times;
    std::vector<double> part3_times;
    
    // 生成固定的搜索词组（3个关键词）
    std::vector<std::string> search_phrase;
    for (int i = 0; i < phrase_len; i++) {
        search_phrase.push_back(generate_random_keyword(6));
    }
    
    std::ofstream outfile("exp4_trapdoor_vs_keywords.txt");
    outfile << "# Experiment 4: Trapdoor Generation Time vs Keyword Count" << std::endl;
    outfile << "# Fixed phrase length: " << phrase_len << std::endl;
    outfile << "# Part 1 (E(1)+t^p): " << avg_time_part1 << " ms (fixed)" << std::endl;
    outfile << "# Each checkpoint averaged over 5 trials" << std::endl;
    outfile << "Keywords(L)\tPart2_U(ms)\tPart3_TW_HS(ms)\tTotal(ms)" << std::endl;
    
    std::cout << "\n关键词数(L)\tPart2 U矩阵(ms)\tPart3 TW+HS(ms)\t总时间(ms)" << std::endl;
    std::cout << "----------------------------------------------------------------" << std::endl;
    
    for (int kw_count = 1; kw_count <= total_keywords; kw_count++) {
        // 插入新关键词
        std::string kw = generate_random_keyword(8);
        base_keywords.push_back(kw);
        std::string doc = "doc_base_" + std::to_string(kw_count);
        
        grpc::Status status = client.fuzzy_update("1", kw, doc, PositionInfo(1, kw_count));
        if (!status.ok()) {
            std::cerr << "插入失败 at " << kw_count << ": " << status.error_message() << std::endl;
        }
        
        // 每100个显示进度
        if (kw_count % 100 == 0) {
            std::cout << "  已插入 " << kw_count << "/" << total_keywords << " 个关键词" << std::endl;
        }
        
        // 到达检查点：测量陷门生成时间（重复5次取平均）
        if (kw_count % checkpoint_interval == 0) {
            int L = kw_count;  // 当前状态数
            
            // 等待服务器处理完成
            std::this_thread::sleep_for(std::chrono::milliseconds(200));
            
            const int num_trials = 5;  // 每个检查点重复5次
            double sum_part2 = 0.0;
            double sum_part3 = 0.0;
            
            for (int trial = 0; trial < num_trials; trial++) {
                // Part 2: 生成二维陷门 U（固定词组长度3）
                auto start_part2 = high_resolution_clock::now();
                
                for (const auto& keyword : search_phrase) {
                    std::set<std::string> fuzzy_set = FuzzyKeywordGenerator::generateFuzzySet(keyword, 1);
                    
                    for (int i = 0; i < L; i++) {
                        std::string state = "state_" + std::to_string(i);
                        for (const auto& fuzzy_variant : fuzzy_set) {
                            std::string tw_j = gen_enc_token_wrapper(fuzzy_variant);
                            std::string u_ij = Util::H1(tw_j + state);
                        }
                    }
                }
                
                auto end_part2 = high_resolution_clock::now();
                double time_part2 = duration_cast<microseconds>(end_part2 - start_part2).count() / 1000.0;
                sum_part2 += time_part2;
                
                // Part 3: 生成 TW 和 HS（随L增长）
                auto start_part3 = high_resolution_clock::now();
                
                for (int i = 0; i < L; i++) {
                    std::string state = "state_" + std::to_string(i);
                    std::string exact_keyword = base_keywords[i];
                    std::string tw_i = gen_enc_token_wrapper(exact_keyword);
                    std::string hs_i = Util::H2(state);
                }
                
                auto end_part3 = high_resolution_clock::now();
                double time_part3 = duration_cast<microseconds>(end_part3 - start_part3).count() / 1000.0;
                sum_part3 += time_part3;
            }
            
            // 计算平均值
            double avg_part2 = sum_part2 / num_trials;
            double avg_part3 = sum_part3 / num_trials;
            double total_time = avg_time_part1 + avg_part2 + avg_part3;
            
            checkpoints.push_back(L);
            part2_times.push_back(avg_part2);
            part3_times.push_back(avg_part3);
            
            std::cout << L << "\t\t" 
                      << std::fixed << std::setprecision(2) << avg_part2 << "\t\t\t"
                      << std::setprecision(2) << avg_part3 << "\t\t"
                      << std::setprecision(2) << total_time << std::endl;
            
            outfile << L << "\t" << avg_part2 << "\t" << avg_part3 << "\t" 
                    << total_time << std::endl;
        }
    }
    
    outfile.close();
    
    std::cout << "\n========================================" << std::endl;
    std::cout << "实验完成！结果已保存到: exp4_trapdoor_vs_keywords.txt" << std::endl;
    std::cout << "\n说明：" << std::endl;
    std::cout << "- Part 1: 固定 ~" << std::fixed << std::setprecision(2) 
              << avg_time_part1 << " ms" << std::endl;
    std::cout << "- Part 2: 二维陷门 U[L×13×3]，随L线性增长" << std::endl;
    std::cout << "- Part 3: 一维陷门 TW[L]+HS[L]，随L线性增长" << std::endl;
    std::cout << "========================================" << std::endl;
    
    return 0;
}

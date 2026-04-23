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

// 声明 gen_enc_token 函数（在 DistSSE 命名空间中）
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
    std::cout << "Experiment 3: Trapdoor Generation Time" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "\n!!! 重要提示 !!!" << std::endl;
    std::cout << "运行前请确保：" << std::endl;
    std::cout << "1. 已删除旧数据库: rm -rf /tmp/fast.sdb /tmp/fast.scadb /tmp/fast.cdb" << std::endl;
    std::cout << "2. rpc_server 正在运行: ./rpc_server /tmp/fast.sdb /tmp/fast.scadb 1 exp3_server.out" << std::endl;
    std::cout << "\n按回车键开始实验..." << std::endl;
    std::cin.get();
    std::cout << "========================================" << std::endl;
    
    // 连接服务器
    auto channel = grpc::CreateChannel("localhost:50051", grpc::InsecureChannelCredentials());
    Client client(channel, "/tmp/exp3.cdb");
    
    // ========================================
    // 准备阶段：插入1000个关键词，产生状态链
    // ========================================
    std::cout << "\n[准备阶段] 插入1000个关键词以产生状态链..." << std::endl;
    std::cout << "（这可能需要几分钟，请耐心等待）" << std::endl;
    std::vector<std::string> base_keywords;
    for (int i = 0; i < 1000; i++) {
        std::string kw = generate_random_keyword(8);
        base_keywords.push_back(kw);
        std::string doc = "doc_base_" + std::to_string(i);
        
        grpc::Status status = client.fuzzy_update("1", kw, doc, PositionInfo(1, i+1));
        if (!status.ok()) {
            std::cerr << "插入失败: " << status.error_message() << std::endl;
            return 1;
        }
        
        if ((i+1) % 100 == 0) {
            std::cout << "  已插入 " << (i+1) << "/1000 个关键词" << std::endl;
        }
    }
    std::cout << "准备完成，已产生状态链（L=1000）" << std::endl;
    
    // 等待服务器处理完成
    std::this_thread::sleep_for(std::chrono::seconds(1));
    
    // ========================================
    // Part 1: E(1) 和 t^p 生成时间测试
    // ========================================
    std::cout << "\n[Part 1] 测试 E(1) 和 t^p 生成时间..." << std::endl;
    
    // 初始化 P3 位置加密
    P3PositionEncryption pos_enc;
    CryptoPP::Integer p(1009);
    CryptoPP::Integer q(1013);
    pos_enc.initialize(p, q);
    
    int num_iterations = 100;  // 重复100次取平均
    double total_time_part1 = 0.0;
    
    for (int iter = 0; iter < num_iterations; iter++) {
        auto start = high_resolution_clock::now();
        
        // 生成 E(1) - 位置1的加密
        std::string enc_one = pos_enc.encrypt_position(PositionInfo(1, 0));
        
        // 生成 t^p - lambda_p (验证参数)
        std::string lambda_p = pos_enc.generate_lambda_p_bytes();
        
        auto end = high_resolution_clock::now();
        double elapsed = duration_cast<microseconds>(end - start).count() / 1000.0;
        total_time_part1 += elapsed;
    }
    
    double avg_time_part1 = total_time_part1 / num_iterations;
    std::cout << "Part 1 平均时间: " << std::fixed << std::setprecision(3) 
              << avg_time_part1 << " ms (基于 " << num_iterations << " 次测试)" << std::endl;
    
    // ========================================
    // Part 2 & 3: 不同词组长度的陷门生成时间
    // ========================================
    std::cout << "\n[Part 2 & 3] 测试不同词组长度的陷门生成时间..." << std::endl;
    std::cout << "词组长度范围: 1-5" << std::endl;
    
    std::ofstream outfile("exp3_trapdoor_results.txt");
    outfile << "# Experiment 3: Trapdoor Generation Time" << std::endl;
    outfile << "# Part 1 (E(1) + t^p): " << std::fixed << std::setprecision(3) 
            << avg_time_part1 << " ms" << std::endl;
    outfile << "PhraseLength\tPart2_U(ms)\tPart3_TW_HS(ms)\tTotal(ms)" << std::endl;
    
    std::cout << "\n词组长度\tPart2 U矩阵(ms)\tPart3 TW+HS(ms)\t总时间(ms)" << std::endl;
    std::cout << "----------------------------------------------------------------" << std::endl;
    
    const int L = 1000;  // 固定状态数
    
    // Part 3: 计算 TW 和 HS（只需计算一次，与词组长度无关）
    // 这是针对状态映射表 Σ 中已存在的关键词和状态
    auto start_part3_fixed = high_resolution_clock::now();
    
    for (int i = 0; i < L; i++) {
        std::string state = "state_" + std::to_string(i);
        std::string exact_keyword = base_keywords[i];  // Σ中的精确关键词
        
        // TW[i] = F(k_s, h(exact_keyword_i))
        std::string tw_i = gen_enc_token_wrapper(exact_keyword);
        
        // HS[i] = H2(st_i)
        std::string hs_i = Util::H2(state);
    }
    
    auto end_part3_fixed = high_resolution_clock::now();
    double time_part3_fixed = duration_cast<microseconds>(end_part3_fixed - start_part3_fixed).count() / 1000.0;
    
    std::cout << "\nPart 3 (TW+HS) 固定时间: " << std::fixed << std::setprecision(3) 
              << time_part3_fixed << " ms (与词组长度无关)" << std::endl;
    std::cout << std::endl;
    
    for (int phrase_len = 1; phrase_len <= 5; phrase_len++) {
        // 为该词组长度生成随机关键词
        std::vector<std::string> phrase_keywords;
        for (int i = 0; i < phrase_len; i++) {
            phrase_keywords.push_back(generate_random_keyword(6));
        }
        
        // Part 2: 生成所有关键词的二维陷门 U
        auto start_part2 = high_resolution_clock::now();
        
        for (const auto& keyword : phrase_keywords) {
            // 生成模糊集（每个关键词约13个变体，编辑距离≤1）
            std::set<std::string> fuzzy_set = FuzzyKeywordGenerator::generateFuzzySet(keyword, 1);
            
            // 生成 U[i][j] = H1(tw'_j || st_i)
            // i 遍历状态（0 到 L-1），j 遍历模糊变体
            for (int i = 0; i < L; i++) {
                std::string state = "state_" + std::to_string(i);  // 模拟状态值
                
                for (const auto& fuzzy_variant : fuzzy_set) {
                    // tw'_j = F(k_s, h(w'_j))
                    std::string tw_j = gen_enc_token_wrapper(fuzzy_variant);
                    
                    // U[i][j] = H1(tw'_j || st_i)
                    std::string u_ij = Util::H1(tw_j + state);
                }
            }
        }
        
        auto end_part2 = high_resolution_clock::now();
        double time_part2 = duration_cast<microseconds>(end_part2 - start_part2).count() / 1000.0;
        
        // Part 3 的时间是固定的（已经在循环外计算）
        double total_time = time_part2 + time_part3_fixed;
        
        std::cout << phrase_len << "\t\t" 
                  << std::fixed << std::setprecision(3) << time_part2 << "\t\t\t"
                  << std::setprecision(3) << time_part3_fixed << "\t\t"
                  << std::setprecision(3) << total_time << std::endl;
        
        outfile << phrase_len << "\t" << time_part2 << "\t" 
                << time_part3_fixed << "\t" << total_time << std::endl;
    }
    
    outfile.close();
    
    std::cout << "\n========================================" << std::endl;
    std::cout << "实验完成！结果已保存到: exp3_trapdoor_results.txt" << std::endl;
    std::cout << "\n说明：" << std::endl;
    std::cout << "- Part 1: 位置验证参数 E(1) 和 t^p 生成时间（固定开销）" << std::endl;
    std::cout << "- Part 2: 二维陷门 U[L×|Wfuzz|×m] 生成时间（随词组长度m线性增长）" << std::endl;
    std::cout << "- Part 3: 一维陷门 TW[L] 和 HS[L] 生成时间（固定开销，针对Σ中的L个状态）" << std::endl;
    std::cout << "\n理论分析：" << std::endl;
    std::cout << "- Part 1: 固定 ~" << std::fixed << std::setprecision(2) << avg_time_part1 << " ms" << std::endl;
    std::cout << "- Part 3: 固定 ~" << std::fixed << std::setprecision(3) << time_part3_fixed << " ms" << std::endl;
    std::cout << "- Part 2: 线性增长，每增加1个关键词约增加 " 
              << std::fixed << std::setprecision(3) << time_part3_fixed << " ms" << std::endl;
    std::cout << "========================================" << std::endl;
    
    return 0;
}

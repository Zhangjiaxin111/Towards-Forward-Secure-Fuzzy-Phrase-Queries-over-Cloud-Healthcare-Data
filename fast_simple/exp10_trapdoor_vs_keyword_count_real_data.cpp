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
#include <map>
#include <algorithm>
#include <sstream>
#include <cctype>
#include <dirent.h>
#include <sys/types.h>

using namespace DistSSE;
using namespace std::chrono;

// 将字符串转换为小写
std::string to_lower(const std::string& str) {
    std::string result = str;
    std::transform(result.begin(), result.end(), result.begin(), 
                   [](unsigned char c) { return std::tolower(c); });
    return result;
}

// 检查字符串是否是有效的关键词
bool is_valid_keyword(const std::string& word) {
    if (word.length() < 3) return false;
    if (word.length() > 20) return false;
    
    for (char c : word) {
        if (!std::isalpha(c)) return false;
    }
    return true;
}

// 从文本文件中提取关键词
std::vector<std::string> extract_keywords_from_file(const std::string& filepath) {
    std::ifstream file(filepath);
    std::vector<std::string> keywords;
    std::string line;
    
    if (!file.is_open()) {
        return keywords;
    }
    
    bool in_header = true;
    
    while (std::getline(file, line)) {
        if (in_header && line.empty()) {
            in_header = false;
            continue;
        }
        
        if (in_header) continue;
        
        std::string word;
        for (char c : line) {
            if (std::isalpha(c)) {
                word += std::tolower(c);
            } else {
                if (!word.empty() && is_valid_keyword(word)) {
                    keywords.push_back(word);
                }
                word.clear();
            }
        }
        if (!word.empty() && is_valid_keyword(word)) {
            keywords.push_back(word);
        }
    }
    
    file.close();
    return keywords;
}

// 声明 gen_enc_token 函数
namespace DistSSE {
    std::string gen_enc_token(const std::string token);
}

// 生成加密 token 的包装函数
std::string gen_enc_token_wrapper(const std::string& keyword) {
    return DistSSE::gen_enc_token(keyword);
}

int main() {
    std::cout << "========================================" << std::endl;
    std::cout << "Experiment 10: Trapdoor Time vs Keyword Count (Real Dataset)" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "\n!!! 重要提示 !!!" << std::endl;
    std::cout << "运行前请确保：" << std::endl;
    std::cout << "1. 已删除旧数据库: rm -rf /tmp/fast.sdb /tmp/fast.scadb /tmp/fast.cdb" << std::endl;
    std::cout << "2. rpc_server 正在运行: ./rpc_server /tmp/fast.sdb /tmp/fast.scadb 1 exp10_server.out" << std::endl;
    std::cout << "\n按回车键开始实验..." << std::endl;
    std::cin.get();
    std::cout << "========================================" << std::endl;
    
    // ========================================
    // 阶段1: 扫描数据集，提取所有关键词
    // ========================================
    std::cout << "\n[阶段1] 扫描Enron数据集，提取所有关键词..." << std::endl;
    
    std::map<std::string, int> keyword_frequency;
    std::vector<std::string> all_documents;
    std::vector<std::string> all_keyword_instances;  // 所有出现过的关键词实例（包含重复）
    
    // 扫描Dataset主目录
    DIR* main_dir = opendir("Dataset");
    if (main_dir == NULL) {
        std::cerr << "无法打开目录: Dataset" << std::endl;
        return 1;
    }
    
    struct dirent* main_entry;
    std::vector<std::string> subdirs;
    
    while ((main_entry = readdir(main_dir)) != NULL) {
        if (main_entry->d_name[0] == '.') continue;
        
        std::string subdir_path = std::string("Dataset/") + main_entry->d_name;
        DIR* test_dir = opendir(subdir_path.c_str());
        if (test_dir != NULL) {
            subdirs.push_back(subdir_path);
            closedir(test_dir);
        }
    }
    closedir(main_dir);
    
    std::cout << "发现 " << subdirs.size() << " 个子目录" << std::endl;
    
    // 扫描所有子目录，收集文档和关键词
    for (size_t i = 0; i < subdirs.size(); i++) {
        DIR* dir = opendir(subdirs[i].c_str());
        if (dir == NULL) continue;
        
        struct dirent* entry;
        int count_in_dir = 0;
        
        while ((entry = readdir(dir)) != NULL) {
            if (entry->d_name[0] == '.') continue;
            
            std::string full_path = subdirs[i] + "/" + entry->d_name;
            std::ifstream test_file(full_path.c_str());
            if (test_file.good()) {
                all_documents.push_back(full_path);
                
                // 提取关键词
                std::vector<std::string> keywords = extract_keywords_from_file(full_path);
                for (const auto& kw : keywords) {
                    keyword_frequency[kw]++;
                    all_keyword_instances.push_back(kw);  // 收集所有实例（包含重复）
                }
                
                test_file.close();
                count_in_dir++;
            }
        }
        closedir(dir);
        
        std::cout << "  " << subdirs[i] << ": 处理 " << count_in_dir 
                  << " 个文件，累计 " << all_documents.size() << " 个" << std::endl;
    }
    
    std::cout << "\n数据集扫描完成！" << std::endl;
    std::cout << "总文件数: " << all_documents.size() << std::endl;
    std::cout << "不同关键词总数: " << keyword_frequency.size() << std::endl;
    std::cout << "所有关键词实例总数: " << all_keyword_instances.size() << std::endl;
    
    // ========================================
    // 阶段2: 打乱所有关键词实例
    // ========================================
    std::cout << "\n[阶段2] 打乱所有关键词实例..." << std::endl;
    
    // 随机打乱
    std::random_device rd;
    std::mt19937 gen(rd());
    std::shuffle(all_keyword_instances.begin(), all_keyword_instances.end(), gen);
    
    std::cout << "已准备 " << all_keyword_instances.size() << " 个关键词实例供随机抽取" << std::endl;
    
    std::cout << "\n按回车键开始实验..." << std::endl;
    std::cin.get();
    
    // ========================================
    // 阶段3: 连接服务器
    // ========================================
    std::cout << "\n[阶段3] 连接服务器..." << std::endl;
    
    auto channel = grpc::CreateChannel("localhost:50051", grpc::InsecureChannelCredentials());
    Client client(channel, "/tmp/exp10.cdb");
    
    std::this_thread::sleep_for(std::chrono::seconds(2));
    
    // 初始化 P3 位置加密
    P3PositionEncryption pos_enc;
    CryptoPP::Integer p(1009);
    CryptoPP::Integer q(1013);
    pos_enc.initialize(p, q);
    
    // 实验参数
    std::vector<int> keyword_counts = {5000, 10000, 15000, 20000, 25000, 30000};
    const int phrase_len = 3;  // 固定词组长度为3
    
    std::cout << "\n实验参数：" << std::endl;
    std::cout << "- 固定词组长度: " << phrase_len << std::endl;
    std::cout << "- 关键词数量规模: ";
    for (int count : keyword_counts) {
        std::cout << count << " ";
    }
    std::cout << std::endl;
    
    // ========================================
    // Part 1: E(1) 和 t^p 生成时间测试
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
    // 主实验：6个规模的陷门生成时间
    // ========================================
    std::cout << "\n[主实验] 测试不同规模下的陷门生成时间..." << std::endl;
    std::cout << "（这将需要较长时间，请耐心等待）" << std::endl;
    
    std::ofstream outfile("exp10_trapdoor_vs_keyword_count_results.txt");
    outfile << "# Experiment 10: Trapdoor Generation Time vs Keyword Count (Real Dataset)" << std::endl;
    outfile << "# Dataset: Enron Email" << std::endl;
    outfile << "# Total unique keywords in dataset: " << keyword_frequency.size() << std::endl;
    outfile << "# Keywords randomly selected from dataset (without pre-filtering)" << std::endl;
    outfile << "# Fixed phrase length: " << phrase_len << std::endl;
    outfile << "# Part 1 (E(1)+t^p): " << std::fixed << std::setprecision(3) << avg_time_part1 << " ms (fixed)" << std::endl;
    outfile << "# Each scale averaged over 3 trials" << std::endl;
    outfile << "Keywords(L)\tPart2_U(ms)\tPart3_TW_HS(ms)\tTotal(ms)" << std::endl;
    
    std::cout << "\n关键词数(L)\tPart2 U矩阵(ms)\tPart3 TW+HS(ms)\t总时间(ms)" << std::endl;
    std::cout << "================================================================" << std::endl;
    
    // 生成固定的搜索词组（3个关键词）
    std::vector<std::string> search_phrase;
    for (int i = 0; i < phrase_len && i < (int)all_keyword_instances.size(); i++) {
        search_phrase.push_back(all_keyword_instances[i]);
    }
    
    std::cout << "固定搜索词: ";
    for (const auto& kw : search_phrase) {
        std::cout << kw << " ";
    }
    std::cout << std::endl << std::endl;
    
    for (int scale_idx = 0; scale_idx < (int)keyword_counts.size(); scale_idx++) {
        int target_count = keyword_counts[scale_idx];
        
        std::cout << "\n========================================" << std::endl;
        std::cout << "规模 " << (scale_idx + 1) << "/6: 插入 " << target_count << " 个关键词" << std::endl;
        std::cout << "========================================" << std::endl;
        
        // 清空数据库和状态
        std::vector<std::string> base_keywords;
        
        // 插入 target_count 个关键词（从打乱后的all_keyword_instances中顺序取出）
        for (int kw_idx = 0; kw_idx < target_count; kw_idx++) {
            if (kw_idx >= (int)all_keyword_instances.size()) {
                std::cout << "警告: 关键词实例不足，仅插入 " << kw_idx << " 个" << std::endl;
                target_count = kw_idx;
                break;
            }
            
            std::string kw = all_keyword_instances[kw_idx];
            base_keywords.push_back(kw);
            std::string doc = "doc_" + std::to_string(kw_idx);
            
            grpc::Status status = client.fuzzy_update("1", kw, doc, PositionInfo(1, kw_idx + 1));
            if (!status.ok()) {
                std::cerr << "插入失败 at " << kw_idx << ": " << status.error_message() << std::endl;
            }
            
            if ((kw_idx + 1) % 5000 == 0) {
                std::cout << "  已插入 " << (kw_idx + 1) << "/" << target_count << " 个关键词" << std::endl;
            }
        }
        
        std::cout << "  已完成 " << target_count << " 个关键词的插入" << std::endl;
        
        // 等待服务器处理完成
        std::this_thread::sleep_for(std::chrono::milliseconds(500));
        
        // 测量陷门生成时间（重复3次取平均）
        const int num_trials = 3;
        double sum_part2 = 0.0;
        double sum_part3 = 0.0;
        
        int L = target_count;  // 当前关键词数
        
        for (int trial = 0; trial < num_trials; trial++) {
            // Part 2: 生成二维陷门 U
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
            
            // Part 3: 生成 TW 和 HS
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
        
        std::cout << L << "\t\t" 
                  << std::fixed << std::setprecision(2) << avg_part2 << "\t\t\t"
                  << std::setprecision(2) << avg_part3 << "\t\t"
                  << std::setprecision(2) << total_time << std::endl;
        
        outfile << L << "\t" << avg_part2 << "\t" << avg_part3 << "\t" 
                << total_time << std::endl;
    }
    
    outfile.close();
    
    std::cout << "\n========================================" << std::endl;
    std::cout << "实验完成！结果已保存到: exp10_trapdoor_vs_keyword_count_results.txt" << std::endl;
    std::cout << "\n说明：" << std::endl;
    std::cout << "- Part 1: 固定 ~" << std::fixed << std::setprecision(2) 
              << avg_time_part1 << " ms" << std::endl;
    std::cout << "- Part 2: 二维陷门 U[L×13×3]，随L线性增长" << std::endl;
    std::cout << "- Part 3: 一维陷门 TW[L]+HS[L]，随L线性增长" << std::endl;
    std::cout << "\n与实验4的对比：" << std::endl;
    std::cout << "- 实验4: 使用随机生成的关键词，规模5000" << std::endl;
    std::cout << "- 实验10: 使用Enron真实数据集关键词，规模5000-30000" << std::endl;
    std::cout << "========================================" << std::endl;
    
    return 0;
}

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

// 检查字符串是否是有效的关键词（英文单词）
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

// 从关键词频率表中选择top-N关键词
std::vector<std::string> select_top_keywords(const std::map<std::string, int>& freq_map, int top_n) {
    std::vector<std::pair<std::string, int> > freq_vec(freq_map.begin(), freq_map.end());
    
    std::sort(freq_vec.begin(), freq_vec.end(),
              [](const std::pair<std::string, int>& a, const std::pair<std::string, int>& b) { 
                  return a.second > b.second; 
              });
    
    std::vector<std::string> result;
    for (int i = 0; i < std::min(top_n, (int)freq_vec.size()); i++) {
        result.push_back(freq_vec[i].first);
    }
    
    return result;
}

// 声明 gen_enc_token 函数（在 DistSSE 命名空间中）
namespace DistSSE {
    std::string gen_enc_token(const std::string token);
}

// 生成加密 token 的包装函数
std::string gen_enc_token_wrapper(const std::string& keyword) {
    return DistSSE::gen_enc_token(keyword);
}

int main() {
    std::cout << "========================================" << std::endl;
    std::cout << "Experiment 9: Trapdoor Generation Time (Real Dataset)" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "\n!!! 重要提示 !!!" << std::endl;
    std::cout << "运行前请确保：" << std::endl;
    std::cout << "1. 已删除旧数据库: rm -rf /tmp/fast.sdb /tmp/fast.scadb /tmp/fast.cdb" << std::endl;
    std::cout << "2. rpc_server 正在运行: ./rpc_server /tmp/fast.sdb /tmp/fast.scadb 1 exp9_server.out" << std::endl;
    std::cout << "\n按回车键开始实验..." << std::endl;
    std::cin.get();
    std::cout << "========================================" << std::endl;
    
    // ========================================
    // 阶段1: 扫描数据集，提取关键词
    // ========================================
    std::cout << "\n[阶段1] 扫描Enron数据集，提取所有关键词..." << std::endl;
    
    std::map<std::string, int> keyword_frequency;
    std::vector<std::string> all_documents;
    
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
    
    // ========================================
    // 阶段2: 随机抽取10000个不同的关键词
    // ========================================
    std::cout << "\n[阶段2] 从所有关键词中随机抽取10000个不同的关键词..." << std::endl;
    
    // 收集所有关键词
    std::vector<std::string> all_keywords;
    for (const auto& pair : keyword_frequency) {
        all_keywords.push_back(pair.first);
    }
    
    std::cout << "总关键词数: " << all_keywords.size() << std::endl;
    
    // 随机抽取10000个
    std::random_device rd;
    std::mt19937 gen(rd());
    std::shuffle(all_keywords.begin(), all_keywords.end(), gen);
    
    std::vector<std::string> base_keywords;
    int target_size = 10000;
    if (all_keywords.size() < (size_t)target_size) {
        std::cout << "警告: 可用关键词数 " << all_keywords.size() 
                  << " 小于 10000，将使用全部 " << all_keywords.size() << " 个关键词" << std::endl;
        base_keywords = all_keywords;
    } else {
        base_keywords.assign(all_keywords.begin(), all_keywords.begin() + target_size);
    }
    
    std::cout << "已随机抽取 " << base_keywords.size() << " 个关键词" << std::endl;
    std::cout << "\n前10个抽取的关键词示例：" << std::endl;
    for (int i = 0; i < 10 && i < (int)base_keywords.size(); i++) {
        std::cout << "  " << (i+1) << ". " << base_keywords[i] 
                  << " (出现 " << keyword_frequency[base_keywords[i]] << " 次)" << std::endl;
    }
    
    std::cout << "\n按回车键继续..." << std::endl;
    std::cin.get();
    
    // ========================================
    // 阶段3: 连接服务器
    // ========================================
    std::cout << "\n[阶段3] 连接服务器..." << std::endl;
    
    auto channel = grpc::CreateChannel("localhost:50051", grpc::InsecureChannelCredentials());
    Client client(channel, "/tmp/exp9.cdb");
    
    std::this_thread::sleep_for(std::chrono::seconds(2));
    
    // ========================================
    // 准备阶段：插入10000个真实关键词，产生状态链
    // ========================================
    std::cout << "\n[准备阶段] 将" << base_keywords.size() << "个真实关键词插入数据库以产生状态链..." << std::endl;
    std::cout << "（这可能需要几分钟，请耐心等待）" << std::endl;
    
    for (int i = 0; i < (int)base_keywords.size(); i++) {
        std::string doc = "doc_base_" + std::to_string(i);
        
        grpc::Status status = client.fuzzy_update("1", base_keywords[i], doc, PositionInfo(1, i+1));
        if (!status.ok()) {
            std::cerr << "插入失败: " << status.error_message() << std::endl;
        }
        
        if ((i+1) % 1000 == 0) {
            std::cout << "  已插入 " << (i+1) << "/" << base_keywords.size() << " 个关键词" << std::endl;
        }
    }
    std::cout << "准备完成，已产生状态链（L=" << base_keywords.size() << "）" << std::endl;
    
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
              << avg_time_part1 << " ms (基于 " << num_iterations << " 次测试)" << std::endl;
    
    // ========================================
    // Part 2 & 3: 不同词组长度的陷门生成时间
    // ========================================
    std::cout << "\n[Part 2 & 3] 测试不同词组长度的陷门生成时间..." << std::endl;
    std::cout << "词组长度范围: 1-5" << std::endl;
    std::cout << "搜索词将从top-1000高频关键词中随机选择" << std::endl;
    
    std::ofstream outfile("exp9_trapdoor_results.txt");
    outfile << "# Experiment 9: Trapdoor Generation Time (Real Dataset)" << std::endl;
    outfile << "# Dataset: Enron Email" << std::endl;
    outfile << "# Total unique keywords in dataset: " << keyword_frequency.size() << std::endl;
    outfile << "# Randomly selected " << base_keywords.size() << " keywords for base insertion" << std::endl;
    outfile << "# Part 1 (E(1) + t^p): " << std::fixed << std::setprecision(3) 
            << avg_time_part1 << " ms" << std::endl;
    outfile << "PhraseLength\tPart2_U(ms)\tPart3_TW_HS(ms)\tTotal(ms)" << std::endl;
    
    std::cout << "\n词组长度\tPart2 U矩阵(ms)\tPart3 TW+HS(ms)\t总时间(ms)" << std::endl;
    std::cout << "----------------------------------------------------------------" << std::endl;
    
    const int L = base_keywords.size();  // 状态链长度
    
    // Part 3: 计算 TW 和 HS（只需计算一次）
    auto start_part3_fixed = high_resolution_clock::now();
    
    for (int i = 0; i < L; i++) {
        std::string state = "state_" + std::to_string(i);
        std::string exact_keyword = base_keywords[i];
        
        std::string tw_i = gen_enc_token_wrapper(exact_keyword);
        std::string hs_i = Util::H2(state);
    }
    
    auto end_part3_fixed = high_resolution_clock::now();
    double time_part3_fixed = duration_cast<microseconds>(end_part3_fixed - start_part3_fixed).count() / 1000.0;
    
    std::cout << "\nPart 3 (TW+HS) 固定时间: " << std::fixed << std::setprecision(3) 
              << time_part3_fixed << " ms (与词组长度无关)" << std::endl;
    std::cout << std::endl;
    
    // 随机选择搜索词
    std::random_device rd_search;
    std::mt19937 gen_search(rd_search());
    std::uniform_int_distribution<> dis(0, base_keywords.size() - 1);
    
    for (int phrase_len = 1; phrase_len <= 5; phrase_len++) {
        // 从随机抽取的1000关键词中随机选择phrase_len个关键词
        std::vector<std::string> phrase_keywords;
        std::set<int> selected_indices;
        
        while (phrase_keywords.size() < (size_t)phrase_len) {
            int idx = dis(gen_search);
            if (selected_indices.find(idx) == selected_indices.end()) {
                phrase_keywords.push_back(base_keywords[idx]);
                selected_indices.insert(idx);
            }
        }
        
        // Part 2: 生成所有关键词的二维陷门 U
        auto start_part2 = high_resolution_clock::now();
        
        for (const auto& keyword : phrase_keywords) {
            // 生成模糊集
            std::set<std::string> fuzzy_set = FuzzyKeywordGenerator::generateFuzzySet(keyword, 1);
            
            // 生成 U[i][j] = H1(tw'_j || st_i)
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
    std::cout << "实验完成！结果已保存到: exp9_trapdoor_results.txt" << std::endl;
    std::cout << "\n说明：" << std::endl;
    std::cout << "- Part 1: 位置验证参数 E(1) 和 t^p 生成时间（固定开销）" << std::endl;
    std::cout << "- Part 2: 二维陷门 U[L×|Wfuzz|×m] 生成时间（随词组长度m线性增长）" << std::endl;
    std::cout << "- Part 3: 一维陷门 TW[L] 和 HS[L] 生成时间（固定开销，针对Σ中的L个状态）" << std::endl;
    std::cout << "\n与实验3(随机关键词)的对比：" << std::endl;
    std::cout << "- 实验3: 使用1000个随机生成的关键词" << std::endl;
    std::cout << "- 实验9: 使用Enron数据集中的10000个随机真实关键词" << std::endl;
    std::cout << "- 理论上Part 2和Part 3的时间应该相近，因为计算复杂度相同" << std::endl;
    std::cout << "========================================" << std::endl;
    
    return 0;
}

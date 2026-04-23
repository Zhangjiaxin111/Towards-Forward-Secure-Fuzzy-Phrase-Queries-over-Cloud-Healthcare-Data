#include "DistSSE.client.h"
#include <iostream>
#include <fstream>
#include <chrono>
#include <random>
#include <iomanip>
#include <vector>
#include <string>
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
    if (word.length() < 3) return false;  // 长度至少3个字符
    if (word.length() > 20) return false; // 长度最多20个字符
    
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
    
    // 跳过邮件头（通常在第一个空行之前）
    bool in_header = true;
    
    while (std::getline(file, line)) {
        // 检测邮件体的开始（空行）
        if (in_header && line.empty()) {
            in_header = false;
            continue;
        }
        
        if (in_header) continue;  // 跳过邮件头
        
        // 分词：按非字母字符分割
        std::istringstream iss(line);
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
    
    // 按频率降序排序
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

int main() {
    std::cout << "========================================" << std::endl;
    std::cout << "Experiment 8: Search Efficiency vs Document Count" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "\n!!! 重要提示 !!!" << std::endl;
    std::cout << "运行前请确保：" << std::endl;
    std::cout << "1. 已删除旧数据库: rm -rf /tmp/fast.sdb /tmp/fast.scadb /tmp/fast.cdb" << std::endl;
    std::cout << "2. rpc_server 正在运行: ./rpc_server /tmp/fast.sdb /tmp/fast.scadb 1 exp8_server.out" << std::endl;
    std::cout << "\n按回车键开始实验..." << std::endl;
    std::cin.get();
    std::cout << "========================================" << std::endl;
    
    // 选择文档数量
    int target_doc_count;
    std::cout << "\n请选择要抽取的文档数量：" << std::endl;
    std::cout << "1. 500个文档" << std::endl;
    std::cout << "2. 1000个文档" << std::endl;
    std::cout << "3. 1500个文档" << std::endl;
    std::cout << "4. 2000个文档" << std::endl;
    std::cout << "5. 2500个文档" << std::endl;
    std::cout << "6. 3000个文档（全部可用文档）" << std::endl;
    std::cout << "请输入选择 (1/2/3/4/5/6): ";
    
    int choice;
    std::cin >> choice;
    std::cin.ignore();
    
    switch (choice) {
        case 1:
            target_doc_count = 500;
            break;
        case 2:
            target_doc_count = 1000;
            break;
        case 3:
            target_doc_count = 1500;
            break;
        case 4:
            target_doc_count = 2000;
            break;
        case 5:
            target_doc_count = 2500;
            break;
        case 6:
            target_doc_count = 3000;
            break;
        default:
            std::cerr << "无效选择，默认使用3000个文档" << std::endl;
            target_doc_count = 3000;
    }
    
    std::cout << "\n已选择：抽取 " << target_doc_count << " 个文档" << std::endl;
    
    // ========================================
    // 阶段1: 扫描整个数据集，收集所有文档
    // ========================================
    std::cout << "\n[阶段1] 扫描整个数据集，收集文档..." << std::endl;
    
    std::vector<std::string> all_documents;
    
    // 扫描Dataset主目录
    DIR* main_dir = opendir("Dataset");
    if (main_dir == NULL) {
        std::cerr << "无法打开目录: Dataset" << std::endl;
        return 1;
    }
    
    struct dirent* main_entry;
    std::vector<std::string> subdirs;
    
    // 首先找出所有子目录
    while ((main_entry = readdir(main_dir)) != NULL) {
        if (main_entry->d_name[0] == '.') continue;
        
        std::string subdir_path = std::string("Dataset/") + main_entry->d_name;
        
        // 检查是否是目录
        DIR* test_dir = opendir(subdir_path.c_str());
        if (test_dir != NULL) {
            subdirs.push_back(subdir_path);
            closedir(test_dir);
        }
    }
    closedir(main_dir);
    
    std::cout << "发现 " << subdirs.size() << " 个子目录" << std::endl;
    
    // 扫描所有子目录，收集文档
    for (size_t i = 0; i < subdirs.size(); i++) {
        DIR* dir = opendir(subdirs[i].c_str());
        if (dir == NULL) continue;
        
        struct dirent* entry;
        int count_in_dir = 0;
        
        while ((entry = readdir(dir)) != NULL) {
            if (entry->d_name[0] == '.') continue;
            
            std::string full_path = subdirs[i] + "/" + entry->d_name;
            
            // 检查是否是文件
            std::ifstream test_file(full_path.c_str());
            if (test_file.good()) {
                all_documents.push_back(full_path);
                test_file.close();
                count_in_dir++;
            }
        }
        closedir(dir);
        
        std::cout << "  " << subdirs[i] << ": 找到 " << count_in_dir 
                  << " 个文件，累计 " << all_documents.size() << " 个" << std::endl;
    }
    
    std::cout << "\n文档收集完成！共收集 " << all_documents.size() << " 个文档" << std::endl;
    
    // ========================================
    // 阶段2: 随机抽取目标数量的文档
    // ========================================
    std::cout << "\n[阶段2] 随机抽取 " << target_doc_count << " 个文档..." << std::endl;
    
    std::vector<std::string> selected_documents = all_documents;
    
    // 如果可用文档少于目标数量，使用全部
    if (selected_documents.size() < (size_t)target_doc_count) {
        std::cout << "警告：可用文档数 " << selected_documents.size() 
                  << " 小于选择的 " << target_doc_count 
                  << "，将使用全部 " << selected_documents.size() << " 个文档" << std::endl;
        target_doc_count = selected_documents.size();
    } else {
        // 随机抽取
        std::random_device rd;
        std::mt19937 gen(rd());
        std::shuffle(selected_documents.begin(), selected_documents.end(), gen);
        selected_documents.resize(target_doc_count);
    }
    
    std::cout << "最终将使用 " << selected_documents.size() << " 个文档进行实验" << std::endl;
    
    // ========================================
    // 阶段3: 提取关键词，统计频率
    // ========================================
    std::cout << "\n[阶段3] 提取所有关键词并统计频率..." << std::endl;
    
    std::map<std::string, int> keyword_frequency;
    std::vector<std::pair<std::string, std::pair<int, int> > > all_keyword_instances;  // (关键词, (doc_id, position))
    
    int total_keywords = 0;
    for (size_t doc_idx = 0; doc_idx < selected_documents.size(); doc_idx++) {
        std::vector<std::string> keywords = extract_keywords_from_file(selected_documents[doc_idx]);
        
        for (size_t pos = 0; pos < keywords.size(); pos++) {
            keyword_frequency[keywords[pos]]++;
            all_keyword_instances.push_back(std::make_pair(keywords[pos], 
                                                           std::make_pair(doc_idx + 1, pos + 1)));
        }
        total_keywords += keywords.size();
        
        if ((doc_idx + 1) % 100 == 0 || doc_idx + 1 == selected_documents.size()) {
            std::cout << "  已处理 " << (doc_idx + 1) << "/" << selected_documents.size() 
                      << " 个文档，累计关键词 " << total_keywords << " 个" << std::endl;
        }
    }
    
    std::cout << "\n关键词统计完成！" << std::endl;
    std::cout << "总关键词实例数: " << total_keywords << std::endl;
    std::cout << "不同关键词总数: " << keyword_frequency.size() << std::endl;
    
    // 选择top-10的高频关键词作为搜索目标
    std::vector<std::string> target_keywords = select_top_keywords(keyword_frequency, 10);
    
    std::cout << "\n选择的top-10高频关键词：" << std::endl;
    for (size_t i = 0; i < target_keywords.size(); i++) {
        std::cout << "  " << (i+1) << ". " << target_keywords[i] 
                  << " (出现 " << keyword_frequency[target_keywords[i]] << " 次)" << std::endl;
    }
    
    std::cout << "\n按回车键继续..." << std::endl;
    std::cin.get();
    
    // 给服务器充分时间恢复
    std::cout << "\n等待系统恢复..." << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(3));
    
    // ========================================
    // 连接服务器
    // ========================================
    grpc::ChannelArguments channel_args;
    channel_args.SetMaxReceiveMessageSize(1536 * 1024 * 1024);
    channel_args.SetMaxSendMessageSize(1536 * 1024 * 1024);
    
    auto channel = grpc::CreateCustomChannel("localhost:50051", 
                                             grpc::InsecureChannelCredentials(),
                                             channel_args);
    Client client(channel, "/tmp/exp8.cdb");
    
    // ========================================
    // 阶段4: 插入所有关键词实例到数据库
    // ========================================
    std::cout << "\n[阶段4] 插入 " << total_keywords << " 个关键词实例..." << std::endl;
    
    auto index_build_start = high_resolution_clock::now();
    
    int insert_errors = 0;
    for (size_t i = 0; i < all_keyword_instances.size(); i++) {
        std::string keyword = all_keyword_instances[i].first;
        int doc_id = all_keyword_instances[i].second.first;
        int position = all_keyword_instances[i].second.second;
        
        std::string doc_name = "doc_" + std::to_string(doc_id);
        
        grpc::Status status = client.fuzzy_update("1", keyword, doc_name,
                                                  PositionInfo(position, doc_id));
        if (!status.ok()) {
            std::cerr << "插入失败 (" << (i+1) << "/" << all_keyword_instances.size() 
                      << "): " << status.error_message() << std::endl;
            insert_errors++;
        }
        
        // 每100个插入后增加延迟，减轻服务器压力
        if ((i + 1) % 100 == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        
        if ((i + 1) % 5000 == 0 || i + 1 == all_keyword_instances.size()) {
            std::cout << "  已插入 " << (i + 1) << "/" << all_keyword_instances.size() 
                      << " 个关键词实例" << std::endl;
        }
    }
    
    auto index_build_end = high_resolution_clock::now();
    double index_build_time = duration_cast<milliseconds>(index_build_end - index_build_start).count() / 1000.0;
    
    std::cout << "关键词插入完成！共 " << insert_errors << " 个插入失败" << std::endl;
    std::cout << "索引构建时间: " << std::fixed << std::setprecision(3) << index_build_time << " 秒" << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(2));
    
    // ========================================
    // 阶段5：预热阶段
    // ========================================
    std::cout << "\n[阶段5] 执行预热查询..." << std::endl;
    for (int i = 0; i < 3; i++) {
        client.fuzzy_search(target_keywords[0]);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    std::cout << "预热完成！" << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(1));
    
    // ========================================
    // 阶段6：测试搜索时间（单关键词 vs 短语搜索）
    // ========================================
    std::cout << "\n[阶段6] 测试搜索时间" << std::endl;
    std::cout << "========================================" << std::endl;
    
    const int num_trials = 5;
    
    std::ofstream outfile("exp8_search_efficiency_vs_docs_results.txt", std::ios::app);
    outfile << "# Experiment 8: Search Efficiency vs Document Count" << std::endl;
    outfile << "# Dataset: Enron Email" << std::endl;
    outfile << "# Document count: " << selected_documents.size() << std::endl;
    outfile << "# Total keyword instances: " << total_keywords << std::endl;
    outfile << "# Unique keywords: " << keyword_frequency.size() << std::endl;
    outfile << "# Target keyword: " << target_keywords[0] << std::endl;
    outfile << "# Index build time: " << std::fixed << std::setprecision(3) << index_build_time << " s" << std::endl;
    outfile << "# Trials per search: " << num_trials << std::endl;
    outfile << "DocCount\tTotalKeywords\tUniqueKeywords\tIndexBuildTime(s)\tMode1_SingleKeyword_AvgTime(ms)\tMode1_StdDev(ms)\tMode2_Phrase_AvgTime(ms)\tMode2_StdDev(ms)" << std::endl;
    
    // ========================================
    // 模式1：单关键词搜索
    // ========================================
    std::cout << "\n模式1：单关键词搜索" << std::endl;
    std::cout << "搜索关键词: \"" << target_keywords[0] << "\"" << std::endl;
    std::cout << "重复次数: " << num_trials << " 次" << std::endl;
    
    std::vector<double> times_mode1;
    for (int trial = 0; trial < num_trials; trial++) {
        auto start = high_resolution_clock::now();
        
        grpc::Status status = client.fuzzy_search(target_keywords[0]);
        
        auto end = high_resolution_clock::now();
        double elapsed = duration_cast<milliseconds>(end - start).count();
        
        if (!status.ok()) {
            std::cerr << "搜索失败 (trial " << (trial+1) << "): " 
                      << status.error_message() << std::endl;
        } else {
            times_mode1.push_back(elapsed);
            std::cout << "  Trial " << (trial+1) << ": " << std::fixed 
                      << std::setprecision(2) << elapsed << " ms" << std::endl;
        }
        
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    
    // 计算平均值和标准差
    double avg_mode1 = 0.0, stddev_mode1 = 0.0;
    if (!times_mode1.empty()) {
        double sum = 0.0;
        for (double t : times_mode1) {
            sum += t;
        }
        avg_mode1 = sum / times_mode1.size();
        
        double var_sum = 0.0;
        for (double t : times_mode1) {
            double diff = t - avg_mode1;
            var_sum += diff * diff;
        }
        stddev_mode1 = std::sqrt(var_sum / times_mode1.size());
        
        std::cout << "模式1 平均搜索时间: " << std::fixed << std::setprecision(2) 
                  << avg_mode1 << " ms ± " << stddev_mode1 << " ms" << std::endl;
    }
    
    // ========================================
    // 模式2：短语搜索
    // ========================================
    std::cout << "\n模式2：短语搜索" << std::endl;
    std::cout << "搜索短语: \"" << target_keywords[0] << " " << target_keywords[1] << "\"" << std::endl;
    std::cout << "重复次数: " << num_trials << " 次" << std::endl;
    
    std::vector<std::string> phrase = {target_keywords[0], target_keywords[1]};
    std::vector<double> times_mode2;
    
    for (int trial = 0; trial < num_trials; trial++) {
        auto start = high_resolution_clock::now();
        
        grpc::Status status = client.fuzzy_phrase_search(phrase);
        
        auto end = high_resolution_clock::now();
        double elapsed = duration_cast<milliseconds>(end - start).count();
        
        if (!status.ok()) {
            std::cerr << "搜索失败 (trial " << (trial+1) << "): " 
                      << status.error_message() << std::endl;
        } else {
            times_mode2.push_back(elapsed);
            std::cout << "  Trial " << (trial+1) << ": " << std::fixed 
                      << std::setprecision(2) << elapsed << " ms" << std::endl;
        }
        
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    
    // 计算平均值和标准差
    double avg_mode2 = 0.0, stddev_mode2 = 0.0;
    if (!times_mode2.empty()) {
        double sum = 0.0;
        for (double t : times_mode2) {
            sum += t;
        }
        avg_mode2 = sum / times_mode2.size();
        
        double var_sum = 0.0;
        for (double t : times_mode2) {
            double diff = t - avg_mode2;
            var_sum += diff * diff;
        }
        stddev_mode2 = std::sqrt(var_sum / times_mode2.size());
        
        std::cout << "模式2 平均搜索时间: " << std::fixed << std::setprecision(2) 
                  << avg_mode2 << " ms ± " << stddev_mode2 << " ms" << std::endl;
    }
    
    // ========================================
    // 保存结果
    // ========================================
    outfile << selected_documents.size() << "\t" << total_keywords << "\t" 
            << keyword_frequency.size() << "\t"
            << std::fixed << std::setprecision(3) << index_build_time << "\t"
            << std::setprecision(2) << avg_mode1 << "\t" << stddev_mode1 << "\t"
            << avg_mode2 << "\t" << stddev_mode2 << std::endl;
    
    outfile.close();
    
    // ========================================
    // 输出总结
    // ========================================
    std::cout << "\n========================================" << std::endl;
    std::cout << "实验完成！" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "文档数: " << selected_documents.size() << std::endl;
    std::cout << "总关键词数: " << total_keywords << std::endl;
    std::cout << "不同关键词数: " << keyword_frequency.size() << std::endl;
    std::cout << "索引构建时间: " << std::fixed << std::setprecision(3) 
              << index_build_time << " 秒" << std::endl;
    std::cout << "模式1 (单关键词): " << std::fixed << std::setprecision(2) 
              << avg_mode1 << " ms ± " << stddev_mode1 << " ms" << std::endl;
    std::cout << "模式2 (短语搜索): " << std::fixed << std::setprecision(2) 
              << avg_mode2 << " ms ± " << stddev_mode2 << " ms" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "结果已追加到: exp8_search_efficiency_vs_docs_results.txt" << std::endl;
    
    return 0;
}

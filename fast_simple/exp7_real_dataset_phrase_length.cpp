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

// 从关键词频率表中选择top-N关键词（用作目标短语）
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
    std::cout << "Experiment 7: Real Dataset Phrase Length" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "\n!!! 重要提示 !!!" << std::endl;
    std::cout << "运行前请确保：" << std::endl;
    std::cout << "1. 已删除旧数据库: rm -rf /tmp/fast.sdb /tmp/fast.scadb /tmp/fast.cdb" << std::endl;
    std::cout << "2. rpc_server 正在运行: ./rpc_server /tmp/fast.sdb /tmp/fast.scadb 1 exp7_server.out" << std::endl;
    std::cout << "\n按回车键开始实验..." << std::endl;
    std::cin.get();
    std::cout << "========================================" << std::endl;
    
    // 选择关键词数量
    int target_keyword_count;
    std::cout << "\n请选择要抽取的关键词实例数量：" << std::endl;
    std::cout << "1. 5000个关键词" << std::endl;
    std::cout << "2. 10000个关键词" << std::endl;
    std::cout << "3. 15000个关键词" << std::endl;
    std::cout << "4. 20000个关键词" << std::endl;
    std::cout << "5. 25000个关键词" << std::endl;
    std::cout << "请输入选择 (1/2/3/4/5): ";
    
    int choice;
    std::cin >> choice;
    std::cin.ignore();
    
    switch (choice) {
        case 1:
            target_keyword_count = 5000;
            break;
        case 2:
            target_keyword_count = 10000;
            break;
        case 3:
            target_keyword_count = 15000;
            break;
        case 4:
            target_keyword_count = 20000;
            break;
        case 5:
            target_keyword_count = 25000;
            break;
        default:
            std::cerr << "无效选择，默认使用25000个关键词" << std::endl;
            target_keyword_count = 25000;
    }
    
    std::cout << "\n已选择：抽取 " << target_keyword_count << " 个关键词实例" << std::endl;
    
    // ========================================
    // 阶段1: 扫描整个数据集，收集所有关键词实例
    // ========================================
    std::cout << "\n[阶段1] 扫描整个数据集，收集关键词..." << std::endl;
    
    // 结构：存储关键词实例 (关键词, 文档ID, 位置)
    struct KeywordInstance {
        std::string keyword;
        int doc_id;
        int position;
    };
    std::vector<KeywordInstance> all_keyword_instances;
    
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
    
    // 扫描所有子目录，收集关键词实例
    int global_doc_id = 0;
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
            if (!test_file.good()) {
                test_file.close();
                continue;
            }
            test_file.close();
            
            // 提取关键词
            std::vector<std::string> keywords = extract_keywords_from_file(full_path);
            global_doc_id++;
            
            for (size_t pos = 0; pos < keywords.size(); pos++) {
                KeywordInstance ki;
                ki.keyword = keywords[pos];
                ki.doc_id = global_doc_id;
                ki.position = pos + 1;
                all_keyword_instances.push_back(ki);
            }
            
            count_in_dir++;
        }
        closedir(dir);
        
        std::cout << "  " << subdirs[i] << ": 处理 " << count_in_dir 
                  << " 个文件，累计关键词 " << all_keyword_instances.size() << " 个" << std::endl;
    }
    
    std::cout << "\n关键词收集完成！共收集 " << all_keyword_instances.size() << " 个关键词实例" << std::endl;
    
    // ========================================
    // 阶段2: 统计关键词频率，选择高频词
    // ========================================
    std::cout << "\n[阶段2] 统计关键词频率..." << std::endl;
    
    std::map<std::string, int> keyword_frequency;
    for (size_t i = 0; i < all_keyword_instances.size(); i++) {
        keyword_frequency[all_keyword_instances[i].keyword]++;
    }
    
    std::cout << "不同关键词总数: " << keyword_frequency.size() << std::endl;
    
    // 选择top-10的高频关键词作为目标短语
    std::vector<std::string> target_keywords = select_top_keywords(keyword_frequency, 10);
    for (size_t i = 0; i < target_keywords.size(); i++) {
        std::cout << "  " << (i+1) << ". " << target_keywords[i] 
                  << " (出现 " << keyword_frequency[target_keywords[i]] << " 次)" << std::endl;
    }
    
    // ========================================
    // 阶段3: 随机抽取目标数量的关键词实例
    // ========================================
    std::cout << "\n[阶段3] 从所有关键词中随机抽取 " << target_keyword_count << " 个实例..." << std::endl;
    
    std::vector<KeywordInstance> target_instances = all_keyword_instances;
    
    std::cout << "总共有 " << target_instances.size() << " 个关键词实例可用" << std::endl;
    
    // 如果不足目标数量，使用全部
    if (target_instances.size() < (size_t)target_keyword_count) {
        std::cout << "警告：总关键词实例数 " << target_instances.size() 
                  << " 小于选择的 " << target_keyword_count 
                  << "，将使用全部 " << target_instances.size() << " 个实例" << std::endl;
        target_keyword_count = target_instances.size();
    } else {
        // 随机抽取
        std::random_device rd;
        std::mt19937 gen(rd());
        std::shuffle(target_instances.begin(), target_instances.end(), gen);
        target_instances.resize(target_keyword_count);
    }
    
    std::cout << "最终将使用 " << target_instances.size() << " 个关键词实例进行实验" << std::endl;
    std::cout << "搜索测试将使用top-10高频关键词进行短语搜索" << std::endl;
    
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
    Client client(channel, "/tmp/exp7.cdb");
    
    // ========================================
    // 阶段4: 插入关键词实例
    // ========================================
    std::cout << "\n[阶段4] 插入 " << target_instances.size() << " 个关键词实例..." << std::endl;
    
    int insert_errors = 0;
    for (size_t i = 0; i < target_instances.size(); i++) {
        std::string doc_name = "doc_" + std::to_string(target_instances[i].doc_id);
        
        grpc::Status status = client.fuzzy_update("1", target_instances[i].keyword, doc_name,
                                                  PositionInfo(target_instances[i].position, 
                                                              target_instances[i].doc_id));
        if (!status.ok()) {
            std::cerr << "插入失败 (" << (i+1) << "/" << target_instances.size() 
                      << "): " << status.error_message() << std::endl;
            insert_errors++;
        }
        
        // 每100个插入后增加延迟，减轻服务器压力
        if ((i + 1) % 100 == 0) {
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
        }
        
        if ((i + 1) % 1000 == 0 || i + 1 == target_instances.size()) {
            std::cout << "  已插入 " << (i + 1) << "/" << target_instances.size() 
                      << " 个关键词实例" << std::endl;
        }
    }
    
    std::cout << "关键词插入完成！共 " << insert_errors << " 个插入失败" << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(2));
    
    // ========================================
    // 预热阶段
    // ========================================
    std::cout << "\n[预热阶段] 执行预热查询..." << std::endl;
    for (int i = 0; i < 3; i++) {
        client.fuzzy_search(target_keywords[0]);
        std::this_thread::sleep_for(std::chrono::milliseconds(100));
    }
    std::cout << "预热完成！" << std::endl;
    std::this_thread::sleep_for(std::chrono::seconds(1));
    
    // ========================================
    // 阶段5：测试不同短语长度的搜索时间
    // ========================================
    std::cout << "\n[阶段5] 测试不同短语长度的搜索时间" << std::endl;
    std::cout << "========================================" << std::endl;
    
    const int num_trials = 5;
    
    std::ofstream outfile("exp7_real_dataset_phrase_length_results.txt");
    outfile << "# Experiment 7: Real Dataset Phrase Length" << std::endl;
    outfile << "# Dataset: Enron Email" << std::endl;
    outfile << "# Total keyword instances used: " << target_instances.size() << std::endl;
    outfile << "# Target keywords: ";
    for (size_t i = 0; i < target_keywords.size(); i++) {
        outfile << target_keywords[i];
        if (i < target_keywords.size() - 1) outfile << ", ";
    }
    outfile << std::endl;
    outfile << "# Trials per length: " << num_trials << std::endl;
    outfile << "PhraseLength\tKeywords\t\tAvgTime(ms)\tStdDev(ms)" << std::endl;
    
    std::cout << "\n短语长度\t关键词\t\t\t\t\t平均时间(ms)\t标准差(ms)" << std::endl;
    std::cout << "------------------------------------------------------------------------" << std::endl;
    
    // 构造不同长度的短语查询
    struct TestQuery {
        int length;
        std::vector<std::string> keywords;
        std::string description;
    };
    
    std::vector<TestQuery> queries;
    for (int len = 1; len <= std::min(5, (int)target_keywords.size()); len++) {
        TestQuery query;
        query.length = len;
        for (int i = 0; i < len; i++) {
            query.keywords.push_back(target_keywords[i]);
        }
        
        query.description = "";
        for (size_t i = 0; i < query.keywords.size(); i++) {
            query.description += query.keywords[i];
            if (i < query.keywords.size() - 1) query.description += " ";
        }
        
        queries.push_back(query);
    }
    
    for (const auto& query : queries) {
        std::cout << "\n测试短语长度 " << query.length << ": " << std::endl;
        std::cout << "关键词: " << query.description << std::endl;
        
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
            
            std::cout << "\n短语长度 " << query.length << " 平均: " 
                      << std::fixed << std::setprecision(2) << avg 
                      << " ms, 标准差: " << std_dev << " ms" << std::endl;
            
            outfile << query.length << "\t" << query.description 
                    << "\t" << avg << "\t" << std_dev << std::endl;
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
    std::cout << "结果已保存到: exp7_real_dataset_phrase_length_results.txt" << std::endl;
    std::cout << "\n说明：" << std::endl;
    std::cout << "- 使用真实Enron邮件数据集" << std::endl;
    std::cout << "- 自动提取高频关键词作为目标短语" << std::endl;
    std::cout << "- 短语长度=1: 单关键字搜索，无位置验证" << std::endl;
    std::cout << "- 短语长度=2-5: 短语搜索，需要位置验证" << std::endl;
    std::cout << "- 预期：词组长度越长，位置验证开销越大" << std::endl;
    std::cout << "========================================" << std::endl;
    
    return 0;
}

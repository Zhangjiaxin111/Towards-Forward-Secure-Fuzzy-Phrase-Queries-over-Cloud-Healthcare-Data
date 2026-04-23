#include "DistSSE.client.h"
#include <iostream>
#include <fstream>
#include <chrono>
#include <random>
#include <iomanip>
#include <thread>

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

// 单次实验运行
double run_experiment(Client& client, int total_docs, int keywords_per_doc, 
                      std::vector<int>& checkpoints, std::vector<double>& times) {
    auto start_total = high_resolution_clock::now();
    
    int checkpoint_idx = 0;
    int current_checkpoint = checkpoints[checkpoint_idx];
    
    for (int doc_id = 1; doc_id <= total_docs; doc_id++) {
        std::string doc_name = "doc_" + std::to_string(doc_id);
        
        // 为每个文档生成固定数量的关键词
        for (int kw_idx = 0; kw_idx < keywords_per_doc; kw_idx++) {
            std::string keyword = generate_random_keyword(6);
            int position = kw_idx + 1;  // 位置从1开始
            
            // 调用真实的fuzzy_update函数（包含模糊集生成、加密等）
            grpc::Status status = client.fuzzy_update("1", keyword, doc_name, PositionInfo(position, doc_id));
            if (!status.ok()) {
                std::cerr << "Update failed: " << status.error_message() << std::endl;
            }
        }
        
        // 每个文档后等待一小段时间，确保服务器处理完成
        std::this_thread::sleep_for(std::chrono::milliseconds(1));
        
        // 检查是否到达检查点
        if (doc_id == current_checkpoint) {
            // 在检查点处等待更长时间，确保所有数据都写入磁盘
            std::this_thread::sleep_for(std::chrono::milliseconds(100));
            auto current_time = high_resolution_clock::now();
            double elapsed = duration_cast<milliseconds>(current_time - start_total).count() / 1000.0;
            times.push_back(elapsed);
            
            std::cout << "  [Checkpoint] " << doc_id << " docs, "
                      << "Time: " << std::fixed << std::setprecision(3) 
                      << elapsed << " seconds" << std::endl;
            
            checkpoint_idx++;
            if (checkpoint_idx < checkpoints.size()) {
                current_checkpoint = checkpoints[checkpoint_idx];
            }
        }
    }
    
    auto end_total = high_resolution_clock::now();
    double total_time = duration_cast<milliseconds>(end_total - start_total).count() / 1000.0;
    
    return total_time;
}

int main(int argc, char* argv[]) {
    if (argc != 4) {
        std::cerr << "Usage: " << argv[0] << " <db_path> <total_docs> <keywords_per_doc>" << std::endl;
        std::cerr << "Example: " << argv[0] << " /tmp/exp1.cdb 5000 50" << std::endl;
        return 1;
    }
    
    std::string db_path = argv[1];
    int total_docs = std::stoi(argv[2]);
    int keywords_per_doc = std::stoi(argv[3]);
    int num_trials = 3;  // 重复3次取平均
    
    std::cout << "========================================" << std::endl;
    std::cout << "Experiment 1: Index Build Time vs Document Count" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Total Documents: " << total_docs << std::endl;
    std::cout << "Keywords per Document: " << keywords_per_doc << std::endl;
    std::cout << "Number of Trials: " << num_trials << std::endl;
    std::cout << "========================================" << std::endl;
    
    // 定义检查点（每500个文档）
    std::vector<int> checkpoints;
    for (int i = 500; i <= total_docs; i += 500) {
        checkpoints.push_back(i);
    }
    
    // 存储每次试验的结果
    std::vector<std::vector<double>> all_trials_times;
    
    // 连接到服务器
    auto channel = grpc::CreateChannel("localhost:50051", grpc::InsecureChannelCredentials());
    
    for (int trial = 0; trial < num_trials; trial++) {
        std::cout << "\n=== Trial " << (trial + 1) << "/" << num_trials << " ===" << std::endl;
        
        // 清空数据库（重新创建客户端实例）
        std::string trial_db = db_path + "_trial" + std::to_string(trial);
        Client client(channel, trial_db);
        
        std::vector<double> times;
        double total_time = run_experiment(client, total_docs, keywords_per_doc, checkpoints, times);
        
        all_trials_times.push_back(times);
        
        std::cout << "Trial " << (trial + 1) << " Total Time: " 
                  << std::fixed << std::setprecision(3) << total_time << " seconds" << std::endl;
    }
    
    // 计算平均值
    std::cout << "\n========================================" << std::endl;
    std::cout << "Average Results (over " << num_trials << " trials):" << std::endl;
    std::cout << "========================================" << std::endl;
    std::cout << "Documents\tAvg Time (s)\tStd Dev (s)" << std::endl;
    std::cout << "----------------------------------------" << std::endl;
    
    std::ofstream outfile("exp1_k" + std::to_string(keywords_per_doc) + "_results.txt");
    outfile << "# Experiment 1: Index Build Time" << std::endl;
    outfile << "# Keywords per document: " << keywords_per_doc << std::endl;
    outfile << "# Trials: " << num_trials << std::endl;
    outfile << "Documents\tAvgTime(s)\tStdDev(s)" << std::endl;
    
    for (size_t i = 0; i < checkpoints.size(); i++) {
        double sum = 0.0;
        for (int trial = 0; trial < num_trials; trial++) {
            sum += all_trials_times[trial][i];
        }
        double avg = sum / num_trials;
        
        // 计算标准差
        double var_sum = 0.0;
        for (int trial = 0; trial < num_trials; trial++) {
            double diff = all_trials_times[trial][i] - avg;
            var_sum += diff * diff;
        }
        double std_dev = std::sqrt(var_sum / num_trials);
        
        std::cout << checkpoints[i] << "\t\t" 
                  << std::fixed << std::setprecision(3) << avg << "\t\t"
                  << std::setprecision(3) << std_dev << std::endl;
        
        outfile << checkpoints[i] << "\t" << avg << "\t" << std_dev << std::endl;
    }
    
    outfile.close();
    std::cout << "\nResults saved to: exp1_k" << keywords_per_doc << "_results.txt" << std::endl;
    std::cout << "========================================" << std::endl;
    
    return 0;
}

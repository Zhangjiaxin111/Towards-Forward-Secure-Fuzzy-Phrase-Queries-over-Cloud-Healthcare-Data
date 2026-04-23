/*
 * Chain State Management for Modified FAST with Fuzzy Search
 * 实现 Algorithm 2 中的链式状态管理
 */

#ifndef DISTSSE_CHAIN_STATE_H
#define DISTSSE_CHAIN_STATE_H

#include <string>
#include <map>
#include <mutex>
#include <cstdio>
#include "DistSSE.Util.h"

namespace DistSSE {

/**
 * 链式状态结构
 * 每个精确关键词维护一条链，模糊变体链接到精确关键词
 */
struct ChainState {
    std::string state_value;  // st_c: 当前状态值（随机生成）
    size_t chain_length;      // 链的长度
    bool is_exact_keyword;    // 是否为精确关键词
    std::string exact_keyword; // 如果是模糊变体，指向精确关键词
    
    ChainState() : state_value(""), chain_length(0), is_exact_keyword(true), exact_keyword("") {}
    
    ChainState(std::string state, size_t length, bool is_exact, std::string exact_kw = "")
        : state_value(state), chain_length(length), is_exact_keyword(is_exact), exact_keyword(exact_kw) {}
};

/**
 * 链式状态管理器
 * 替代原来的计数器机制
 */
class ChainStateManager {
private:
    // 关键词 -> 链状态的映射
    std::map<std::string, ChainState> state_map;
    std::mutex state_mtx;
    
public:
    /**
     * 获取关键词的当前状态
     * 如果不存在，则初始化一个新状态
     */
    ChainState getState(const std::string& keyword, bool is_exact = true, const std::string& exact_kw = "") {
        std::lock_guard<std::mutex> lock(state_mtx);
        
        auto it = state_map.find(keyword);
        if (it != state_map.end()) {
            return it->second;
        }
        
        // 初始化新状态：st_c ← {0,1}^λ
        std::string initial_state = Util::generate_random_block(16); // 128位随机值
        ChainState new_state(initial_state, 0, is_exact, exact_kw);
        state_map[keyword] = new_state;
        
        return new_state;
    }
    
    /**
     * 更新关键词的链状态
     * 生成新的状态值： st_{c+1} ← {0,1}^λ
     */
    ChainState updateState(const std::string& keyword) {
        std::lock_guard<std::mutex> lock(state_mtx);
        
        auto it = state_map.find(keyword);
        if (it == state_map.end()) {
            // 不应该发生，但为了安全还是处理
            std::string initial_state = Util::generate_random_block(16);
            ChainState new_state(initial_state, 1, true, "");
            state_map[keyword] = new_state;
            return new_state;
        }
        
        // 生成新的随机状态
        std::string new_state_value = Util::generate_random_block(16);
        it->second.state_value = new_state_value;
        it->second.chain_length++;
        
        return it->second;
    }
    
    /**
     * 设置状态（用于从数据库恢复）
     */
    void setState(const std::string& keyword, const ChainState& state) {
        std::lock_guard<std::mutex> lock(state_mtx);
        state_map[keyword] = state;
    }
    
    /**
     * 获取所有状态（用于持久化）
     */
    std::map<std::string, ChainState> getAllStates() {
        std::lock_guard<std::mutex> lock(state_mtx);
        return state_map;
    }
    
    /**
     * 检查关键词是否存在
     */
    bool hasState(const std::string& keyword) {
        std::lock_guard<std::mutex> lock(state_mtx);
        return state_map.find(keyword) != state_map.end();
    }
    
    /**
     * 获取链的长度
     */
    size_t getChainLength(const std::string& keyword) {
        std::lock_guard<std::mutex> lock(state_mtx);
        
        auto it = state_map.find(keyword);
        if (it != state_map.end()) {
            return it->second.chain_length;
        }
        return 0;
    }
    
    /**
     * 序列化状态（用于存储）
     * 使用十六进制编码避免二进制数据与分隔符冲突
     */
    std::string serializeState(const ChainState& state) {
        // 将 state_value 转为十六进制字符串
        std::string hex_state;
        for (unsigned char c : state.state_value) {
            char buf[3];
            sprintf(buf, "%02x", c);
            hex_state += buf;
        }
        
        // 格式: hex_state_value|chain_length|is_exact|exact_keyword
        return hex_state + "|" + 
               std::to_string(state.chain_length) + "|" +
               (state.is_exact_keyword ? "1" : "0") + "|" +
               state.exact_keyword;
    }
    
    /**
     * 反序列化状态（用于加载）
     * 从十六进制字符串恢复二进制数据
     */
    ChainState deserializeState(const std::string& serialized) {
        try {
            size_t pos1 = serialized.find('|');
            size_t pos2 = serialized.find('|', pos1 + 1);
            size_t pos3 = serialized.find('|', pos2 + 1);
            
            if (pos1 == std::string::npos || pos2 == std::string::npos || pos3 == std::string::npos) {
                // 格式错误，返回空状态
                return ChainState();
            }
            
            // 将十六进制字符串转回二进制
            std::string hex_state = serialized.substr(0, pos1);
            std::string state_value;
            
            // 检查是否为有效的十六进制字符串（偶数长度，只包含0-9a-f）
            if (hex_state.length() % 2 != 0) {
                return ChainState(); // 无效格式
            }
            
            for (size_t i = 0; i < hex_state.length(); i += 2) {
                std::string byte_str = hex_state.substr(i, 2);
                // 检查是否为有效的十六进制字符
                if (byte_str.find_first_not_of("0123456789abcdefABCDEF") != std::string::npos) {
                    return ChainState(); // 包含非十六进制字符
                }
                unsigned char byte = static_cast<unsigned char>(std::stoul(byte_str, nullptr, 16));
                state_value += byte;
            }
            
            size_t chain_length = std::stoul(serialized.substr(pos1 + 1, pos2 - pos1 - 1));
            bool is_exact = (serialized.substr(pos2 + 1, pos3 - pos2 - 1) == "1");
            std::string exact_kw = serialized.substr(pos3 + 1);
            
            return ChainState(state_value, chain_length, is_exact, exact_kw);
            
        } catch (const std::exception& e) {
            // 反序列化失败，返回空状态
            return ChainState();
        }
    }
};

} // namespace DistSSE

#endif // DISTSSE_CHAIN_STATE_H

/*
 * Fuzzy Keyword Generation for DistSSE
 * 为关键词生成编辑距离 ≤ 1 的所有模糊变体
 */

#ifndef DISTSSE_FUZZY_H
#define DISTSSE_FUZZY_H

#include <string>
#include <vector>
#include <set>
#include <algorithm>

namespace DistSSE {

class FuzzyKeywordGenerator {
public:
    /**
     * 基于通配符技术生成模糊关键词变体集合
     * 
     * 规则：
     * 1. 原始关键词（d=0）
     * 2. 在每个位置插入通配符（d=1，插入/删除操作）：*w, w[0]*w[1:], ..., w*
     * 3. 替换每个字符为通配符（d=1，替换操作）：*w[1:], w[0]*w[2:], ..., w[:-1]*
     * 
     * 例如: "cat" → {cat, *cat, c*at, ca*t, cat*, *at, c*t, ca*}  (8种)
     *       "heart" → {heart, *heart, h*eart, he*art, hea*rt, hear*t, heart*, 
     *                  *eart, h*art, he*rt, hea*t, hear*}  (12种)
     * 
     * 总数 = 1 + (length+1) + length = 2*length + 2
     * 
     * @param keyword 原始关键词
     * @return 模糊变体集合（使用通配符 '*' 表示编辑距离≤1）
     */
    static std::set<std::string> generateFuzzySet(const std::string& keyword, int max_distance = 1) {
        std::set<std::string> fuzzy_set;
        
        // 添加原始关键词（编辑距离 = 0）
        fuzzy_set.insert(keyword);
        
        if (max_distance >= 1 && !keyword.empty()) {
            size_t len = keyword.length();
            
            // 类型1: 插入通配符（模拟插入/删除操作）
            // 在每个位置前后插入 '*'，共 length+1 个位置
            for (size_t i = 0; i <= len; ++i) {
                std::string variant = keyword.substr(0, i) + "*" + keyword.substr(i);
                fuzzy_set.insert(variant);
            }
            
            // 类型2: 替换字符为通配符（模拟替换操作）
            // 替换每个字符为 '*'，共 length 个位置
            for (size_t i = 0; i < len; ++i) {
                std::string variant = keyword.substr(0, i) + "*" + keyword.substr(i + 1);
                fuzzy_set.insert(variant);
            }
        }
        
        return fuzzy_set;
    }
    
    /**
     * 计算两个字符串的编辑距离
     */
    static int editDistance(const std::string& s1, const std::string& s2) {
        int m = s1.length();
        int n = s2.length();
        
        std::vector<std::vector<int>> dp(m + 1, std::vector<int>(n + 1));
        
        for (int i = 0; i <= m; ++i) dp[i][0] = i;
        for (int j = 0; j <= n; ++j) dp[0][j] = j;
        
        for (int i = 1; i <= m; ++i) {
            for (int j = 1; j <= n; ++j) {
                if (s1[i - 1] == s2[j - 1]) {
                    dp[i][j] = dp[i - 1][j - 1];
                } else {
                    dp[i][j] = 1 + std::min({dp[i - 1][j],      // 删除
                                              dp[i][j - 1],      // 插入
                                              dp[i - 1][j - 1]}); // 替换
                }
            }
        }
        
        return dp[m][n];
    }
};

} // namespace DistSSE

#endif // DISTSSE_FUZZY_H

/*
 * Position Encryption for DistSSE based on P3 scheme
 * 基于P3方案的双线性映射和同态加密的关键词位置加密
 * 参考论文: "Secure Phrase Search for Intelligent Processing of Encrypted Data in Cloud-Based IoT"
 */

#ifndef DISTSSE_POSITION_ENCRYPTION_H
#define DISTSSE_POSITION_ENCRYPTION_H

#include "DistSSE.Util.h"
#include <pbc/pbc.h>
#include <gmp.h>
#include <string>

namespace DistSSE {

    // 位置信息结构 - 基于论文中的位置表示
    struct PositionInfo {
        uint32_t location;       // 关键词在文档中的位置（对应论文中的l_jr）
        uint32_t document_id;    // 文档标识符（对应论文中的f_ij）
        
        PositionInfo() : location(0), document_id(0) {}
        PositionInfo(uint32_t loc, uint32_t doc_id) 
            : location(loc), document_id(doc_id) {}
    };

    // P3方案的位置加密类（使用PBC实现真实双线性映射）
    class P3PositionEncryption {
    private:
        pairing_t pairing;   // e: G1 x G2 -> GT
        element_t g;         // G1 生成元
        element_t h;         // G1 中用于位置加密的基
        element_t psi_p;     // λ^p（G2 元素），用于 e(E(x), ψ) 判定
        element_t psi_h;     // h^λ（G1 元素），用于验证时消除随机数
        mpz_t group_order;   // 群阶
        bool pairing_initialized;

        std::string serialize_element(const element_t& elem) const;
        void deserialize_element_G1(element_t& elem, const std::string& bytes) const;
        void deserialize_element_G2(element_t& elem, const std::string& bytes) const;
        
    public:
        P3PositionEncryption();
        ~P3PositionEncryption();
        
        // 通过PBC参数文件初始化
        void initialize_from_param_file(const std::string& param_file_path);
        void initialize(const CryptoPP::Integer& p_param, const CryptoPP::Integer& q_param);
        
        // 加密位置信息（对应论文中的位置加密：c_jy = g^{l_jy} * h^{r_jy}）
        std::string encrypt_position(const PositionInfo& pos);
        
        // 解密位置信息
        PositionInfo decrypt_position(const std::string& encrypted_pos);
        
        // 生成位置搜索令牌（对应论文中的trapdoor生成）
        std::string generate_position_trapdoor(const PositionInfo& target_pos);
        
        // 验证位置关系（对应论文中的短语识别算法）
        // 检查两个位置是否连续：a - b + 1 = 0
        bool verify_consecutive_positions(const std::string& pos1_encrypted, 
                                          const std::string& pos2_encrypted,
                                          const std::string& enc_one);
        
        std::string compute_position_difference(const std::string& pos1_encrypted, 
                                                const std::string& pos2_encrypted,
                                                const std::string& enc_one);
        
        // 基于双线性映射的位置验证（参考论文图中的方法）
        // c(E(x), t^p) = c(g^x * h^r, t^p) 应该等于 1 当且仅当 x = 0
        bool verify_position_bilinear(const std::string& pos_difference_encrypted, 
                                     const std::string& dispersal_factor);
        
        void set_dispersal_factor(const std::string& lambda_enc);
        
        void set_psi_h(const std::string& psi_h_enc);

        // 生成 λ^p（序列化后返回，供客户端 trapdoor 使用）
        std::string generate_lambda_p_bytes();
        
        // 获取 G1 生成元 g（客户端需要此值生成 trapdoor）
        std::string get_generator_g_bytes() const;
        
        // 获取 h^λ（用于消除随机数）
        std::string get_psi_h_bytes() const;
    };

    // 位置加密工具函数
    class P3PositionUtils {
    public:
        // 将位置信息转换为字符串
        static std::string position_to_string(const PositionInfo& pos);
        
        // 从字符串恢复位置信息
        static PositionInfo string_to_position(const std::string& str);
        
        // 计算位置信息的哈希值
        static std::string hash_position(const PositionInfo& pos);
        
        // 位置信息填充到固定长度
        static std::string pad_position_string(const std::string& pos_str, size_t target_length);
        
        // 生成随机数（用于同态加密）
        static CryptoPP::Integer generate_random_number(const CryptoPP::Integer& n);
    };

} // namespace DistSSE

#endif // DISTSSE_POSITION_ENCRYPTION_H

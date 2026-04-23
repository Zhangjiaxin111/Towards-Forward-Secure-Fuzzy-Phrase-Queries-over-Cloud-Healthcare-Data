/* 
 * Created by Xiangfu Song on 10/21/2016.
 * Email: bintasong@gmail.com
 * 
 */
#ifndef DISTSSE_CLIENT_H
#define DISTSSE_CLIENT_H

#include <grpc++/grpc++.h>

#include "DistSSE.grpc.pb.h"

#include "DistSSE.Util.h"
#include "DistSSE.position_encryption.h"
#include "DistSSE.chain_state.h"
#include "DistSSE.fuzzy.h"

#include "logger.h"
#include <stdexcept>

using grpc::Channel;
using grpc::ClientContext;
using grpc::ClientReaderInterface;
using grpc::ClientWriterInterface;
using grpc::ClientAsyncResponseReaderInterface;

using grpc::Status;

using namespace CryptoPP;

// 用来生成 kw
byte k_s[17] = "0123456789abcdef";
byte iv_s[17] = "0123456789abcdef";


/*
// 用来生成加密 label
byte k_l[17] = "abcdef1234567890";
byte iv_l[17] = "0123456789abcdef";

// 用来生成搜索 token
byte k_st[17] = "123456789abcdef0";
byte iv_st[17] = "0abcdef123456789";
*/

extern int max_keyword_length;
extern int max_nodes_number;

namespace DistSSE {

    class Client {
    private:
        std::unique_ptr <RPC::Stub> stub_;
        rocksdb::DB *cs_db;
        std::mutex sc_mtx;
        std::mutex uc_mtx;
        std::map <std::string, size_t> sc_mapper;
        std::map <std::string, size_t> uc_mapper;
        
        // 新增：链式状态管理器
        ChainStateManager chain_state_mgr;
        
        // P3 位置加密实例（共享）
        P3PositionEncryption pos_enc;
        bool pos_enc_initialized;
        
    public:
        Client(std::shared_ptr <Channel> channel, std::string db_path) : stub_(RPC::NewStub(channel)), pos_enc_initialized(false) {
            rocksdb::Options options;
            // Util::set_db_common_options(options);
            // set options for merge operation
            rocksdb::Options simple_options;
            simple_options.create_if_missing = true;
            simple_options.merge_operator.reset(new rocksdb::StringAppendOperator());
            simple_options.use_fsync = true;
            rocksdb::Status status = rocksdb::DB::Open(simple_options, db_path, &cs_db);
            
            // 初始化 P3 位置加密
            try {
                CryptoPP::Integer p(1009);
                CryptoPP::Integer q(1013);
                pos_enc.initialize(p, q);
                pos_enc_initialized = true;
            } catch (const std::exception& e) {
                std::cerr << "Failed to initialize P3 encryption: " << e.what() << std::endl;
                pos_enc_initialized = false;
            }
            
            // load all sc, uc to memory
            rocksdb::Iterator *it = cs_db->NewIterator(rocksdb::ReadOptions());
            std::string key;
            std::string value;
            size_t counter = 0;
            for (it->SeekToFirst(); it->Valid(); it->Next()) {
                key = it->key().ToString();
                value = it->value().ToString();
                std::cout << key + " " + value << std::endl;
                
                if (key[0] == 's') {
                    sc_mapper[key.substr(1, key.length() - 1)] = std::stoi(value);
                } else if (key[0] == 'u') {
                    uc_mapper[key.substr(1, key.length() - 1)] = std::stoi(value);
                } else if (key[0] == 'c') {
                    // 加载链式状态: c<keyword> -> serialized_chain_state
                    ChainState state = chain_state_mgr.deserializeState(value);
                    chain_state_mgr.setState(key.substr(1), state);
                }
                counter++;
            }

            // assert( it->status().ok() ); // Check for any errors found during the scan
            /*if(it->status().ok() == 0 ) */{
                std::cout << "client db status: " << it->status().ToString() << std::endl;
            }
            delete it;
            std::cout << "Just remind, previous keyword counter: " << counter / 2 << std::endl;
        }

        // 获取客户端状态数量 L（用于诊断）
        size_t getStateCount() {
            auto all_states = chain_state_mgr.getAllStates();
            return all_states.size();
        }

        ~Client() {

            // must store 'sc' and 'uc' to disk

            size_t keyword_counter = 0;
            std::map<std::string, size_t>::iterator it;
            for (it = sc_mapper.begin(); it != sc_mapper.end(); ++it) {
                store("s" + it->first, std::to_string(it->second));
                keyword_counter++;
            }

            for (it = uc_mapper.begin(); it != uc_mapper.end(); ++it) {
                store("u" + it->first, std::to_string(it->second));
            }
            
            // 保存链式状态
            auto all_states = chain_state_mgr.getAllStates();
            for (const auto& pair : all_states) {
                std::string serialized = chain_state_mgr.serializeState(pair.second);
                store("c" + pair.first, serialized);
            }
            
            std::cout << "Total keyword: " << keyword_counter << std::endl;

            delete cs_db;

            std::cout << "Bye~ " << std::endl;
        }

        int store(const std::string k, const std::string v) {
            rocksdb::Status s = cs_db->Delete(rocksdb::WriteOptions(), k);
            s = cs_db->Put(rocksdb::WriteOptions(), k, v);
            if (s.ok()) return 0;
            else return -1;
        }

        std::string get(const std::string k) {
            std::string tmp;
            rocksdb::Status s = cs_db->Get(rocksdb::ReadOptions(), k, &tmp);
            if (s.ok()) return tmp;
            else return "";
        }

        int get_search_time(std::string w) {

            int search_time = 0;

            std::map<std::string, size_t>::iterator it;

            it = sc_mapper.find(w);

            if (it != sc_mapper.end()) {
                search_time = it->second;
            } else {
                // std::string value = get("s" + w );

                // search_time = value == "" ? 0 : std::stoi(value);

                set_search_time(w, search_time); // cache search_time into sc_mapper
            }
            return search_time;
        }

        int set_search_time(std::string w, int search_time) {
            //设置单词w更新次数为update_time
            {
                std::lock_guard <std::mutex> lock(sc_mtx);
                sc_mapper[w] = search_time;
            }
            // no need to store, because ti will be done in ~Client
            // store(w + "_search", std::to_string(search_time));
            return 0;
        }

        void increase_search_time(std::string w) {
            {
                // std::lock_guard<std::mutex> lock(sc_mtx);
                set_search_time(w, get_search_time(w) + 1);
            }
        }

        size_t get_update_time(std::string w) {
            size_t update_time = 0;
            std::map<std::string, size_t>::iterator it;
            it = uc_mapper.find(w);
            if (it != uc_mapper.end()) {
                update_time = it->second; // TODO need to lock when read, but for our scheme, no need
            } else {
                // std::string value = get("u" + w );
                // update_time = value == "" ? 0 : std::stoi(value);
                set_update_time(w, update_time);
            }
            return update_time;
        }

        int set_update_time(std::string w, int update_time) {
            {
                //std::lock_guard <std::mutex> lock(uc_mtx);
                std::mutex m;
                std::lock_guard <std::mutex> lockGuard(m);
                uc_mapper[w] = update_time;
            }
            return 0;
        }

        void increase_update_time(std::string w) {
            {
                //std::lock_guard<std::mutex> lock(uc_mtx);
                set_update_time(w, get_update_time(w) + 1);
            }
        }

        std::string gen_enc_token(const std::string token) {
            // 使用padding方式将所有字符串补齐到16的整数倍长度
            std::string token_padding;
            std::string enc_token;
            try {
                CFB_Mode<AES>::Encryption e;
                e.SetKeyWithIV(k_s, AES128_KEY_LEN, iv_s, (size_t) AES::BLOCKSIZE);
                token_padding = Util::padding(token);
                byte cipher_text[token_padding.length()];
                e.ProcessData(cipher_text, (byte *) token_padding.c_str(), token_padding.length());
                enc_token = std::string((const char *) cipher_text, token_padding.length());
            }
            catch (const CryptoPP::Exception &e) {
                std::cerr << "in gen_enc_token() " << e.what() << std::endl;
                exit(1);
            }
            return enc_token;
        }

        void gen_update_token(std::string op, std::string w, std::string ind, std::string &l, std::string &e) {
            try {
                std::string enc_token;
                std::string kw, tw;
                // get update time of `w` for `node`
                size_t sc, uc;

                uc = get_update_time(w);
                sc = get_search_time(w);
                // tw = gen_enc_token(k_s, AES128_KEY_LEN, iv_s, w + "|" + std::to_string(-1) );
                // 模拟F
                tw = gen_enc_token(w);
                // 模拟P
                gen_enc_token(w);

                // generating update pair, which is (l, e)
                std::string payload = build_payload(op, ind, "");
                l = Util::H1(tw + std::to_string(uc + 1));
                e = Util::Xor(payload, Util::H2(tw + std::to_string(uc + 1)));
                increase_update_time(w);
            }
            catch (const CryptoPP::Exception &e) {
                std::cerr << "in gen_update_token() " << e.what() << std::endl;
                exit(1);
            }
            catch (const std::exception &e) {
                std::cerr << "in gen_update_token() " << e.what() << std::endl;
                exit(1);
            }
        }
        
        void gen_update_token(std::string op, std::string w, std::string ind, std::string pos, std::string &l, std::string &e) {
            try {
                std::string enc_token;
                std::string kw, tw;
                // get update time of `w` for `node`
                size_t sc, uc;

                uc = get_update_time(w);
                sc = get_search_time(w);
                // tw = gen_enc_token(k_s, AES128_KEY_LEN, iv_s, w + "|" + std::to_string(-1) );
                // 模拟F
                tw = gen_enc_token(w);
                // 模拟P
                gen_enc_token(w);

                std::string payload = build_payload(op, ind, pos);

                l = Util::H1(tw + std::to_string(uc + 1));
                e = Util::Xor(payload, Util::H2(tw + std::to_string(uc + 1)));
                increase_update_time(w);
            }
            catch (const CryptoPP::Exception &e) {
                std::cerr << "in gen_update_token() " << e.what() << std::endl;
                exit(1);
            }
            catch (const std::exception &e) {
                std::cerr << "in gen_update_token() " << e.what() << std::endl;
                exit(1);
            }
        }
        
        // 基于P3方案的位置加密更新令牌生成
        void gen_update_token_p3(std::string op, std::string w, std::string ind, 
                                const PositionInfo& pos_info, std::string &l, std::string &e) {
            try {
                // 创建P3位置加密实例
                P3PositionEncryption pos_enc;
                
                // 初始化加密参数（实际应用中应该从配置中读取）
                CryptoPP::Integer p(1009);  // 示例素数
                CryptoPP::Integer q(1013);  // 示例素数
                pos_enc.initialize(p, q);
                
                // 加密位置信息
                std::string encrypted_pos = pos_enc.encrypt_position(pos_info);
                std::string payload = build_payload(op, ind, encrypted_pos);

                size_t uc = get_update_time(w);
                size_t sc = get_search_time(w);
                
                std::string tw = gen_enc_token(w);
                gen_enc_token(w);
                
                l = Util::H1(tw + std::to_string(uc + 1));
                e = Util::Xor(payload, Util::H2(tw + std::to_string(uc + 1)));
                increase_update_time(w);
            }
            catch (const std::exception &e) {
                std::cerr << "in gen_update_token_p3() " << e.what() << std::endl;
                exit(1);
            }
        }
        
        /**
         * Algorithm 2: Update - 基于链式状态和模糊搜索的更新
         * @param op 操作类型 (1=add)
         * @param w 精确关键词
         * @param ind 文档标识符
         * @param loc 位置信息
         * @return UpdateRequestMessage 列表（包含精确关键词和模糊变体）
         */
        std::vector<UpdateRequestMessage> gen_fuzzy_update_tokens(
            std::string op, 
            std::string w, 
            std::string ind, 
            const PositionInfo& loc) {
            
            std::vector<UpdateRequestMessage> messages;
            
            try {
                if (!pos_enc_initialized) {
                    throw std::runtime_error("P3 encryption not initialized");
                }
                
                // Step 1: 生成 t_w = F(k_s, h(w))
                std::string tw = gen_enc_token(w);
                
                // Step 2: 获取当前状态 st_c（如果不存在则返回标记）
                ChainState current_state = chain_state_mgr.getState(w, true, "");
                bool is_first_update = (current_state.chain_length == 0);
                std::string st_c = current_state.state_value;
                
                if (is_first_update) {
                    logger::log(logger::INFO) << "First update for '" << w << "', st_c = ⊥ (empty)" << std::endl;
                } else {
                    logger::log(logger::INFO) << "Current chain state for '" << w << "': " 
                        << Util::str2hex(st_c.substr(0, 8)) << ", length=" 
                        << current_state.chain_length << std::endl;
                }
                
                // Step 3: 生成新状态 st_{c+1} ← {0,1}^λ
                ChainState new_state = chain_state_mgr.updateState(w);
                std::string st_c_plus_1 = new_state.state_value;
                
                logger::log(logger::INFO) << "New chain state for '" << w << "': " 
                    << Util::str2hex(st_c_plus_1.substr(0, 8)) << ", length=" 
                    << new_state.chain_length << std::endl;
                logger::log(logger::INFO) << "  Full st_c_plus_1(hex)=" << Util::str2hex(st_c_plus_1) << std::endl;
                
                // Step 4: 位置加密 encloc = g^loc · h^r
                std::string encloc = pos_enc.encrypt_position(loc);
                
                // Step 4.5: 填充ind到固定长度（100字节）
                std::string padded_ind = ind;
                if (padded_ind.length() < 100) {
                    padded_ind.resize(100, '\0');  // 用空字符填充到100字节
                }
                
                // Step 5: 计算 e（区分第一次更新和后续更新）
                std::string payload;
                if (is_first_update) {
                    // 第一次更新：e ← ((⊥ || op || encloc || ind) ⊕ H2(st_1))
                    // 为了统一处理，⊥用16字节的0填充
                    std::string empty_state(16, '\0');
                    payload = empty_state + op + encloc + padded_ind;
                    logger::log(logger::INFO) << "First update: using empty state (16 zeros) in payload" << std::endl;
                } else {
                    // 后续更新：e ← ((st_c || op || encloc || ind) ⊕ H2(st_{c+1}))
                    payload = st_c + op + encloc + padded_ind;  // 使用实际的旧状态
                    logger::log(logger::INFO) << "Subsequent update: using st_c=" 
                        << Util::str2hex(st_c.substr(0, 8)) << " in payload" << std::endl;
                }
                std::string e = Util::Xor(payload, Util::H2(st_c_plus_1));
                
                logger::log(logger::INFO) << "  Encryption key H2(st_c_plus_1)=" 
                    << Util::str2hex(Util::H2(st_c_plus_1)) << std::endl;
                
                // Step 6: 计算索引地址 u ← H1(t_w || st_{c+1})
                std::string u = Util::H1(tw + st_c_plus_1);
                
                // Step 7: 创建精确关键词的更新消息
                UpdateRequestMessage exact_msg;
                exact_msg.set_l(u);  // 索引地址
                exact_msg.set_e(e);  // 索引值
                exact_msg.set_counter(0);
                messages.push_back(exact_msg);
                
                logger::log(logger::INFO) << "Generated exact keyword token: u(full)=" 
                    << Util::str2hex(u) << std::endl;
                logger::log(logger::INFO) << "  e.length()=" << e.length() << std::endl;
                
                // Step 8: 生成模糊关键词集合（编辑距离 ≤ 1）
                std::set<std::string> fuzzy_set = FuzzyKeywordGenerator::generateFuzzySet(w, 1);
                
                // Step 8.5: 生成旧状态下的模糊索引地址（用于删除）
                std::set<std::string> U_fuzz_delete;
                if (!is_first_update) {
                    // 只有非第一次更新才需要删除旧的模糊索引
                    for (const std::string& w_prime : fuzzy_set) {
                        if (w_prime == w) continue;
                        std::string tw_prime = gen_enc_token(w_prime);
                        std::string u_old = Util::H1(tw_prime + st_c);  // 基于旧状态
                        U_fuzz_delete.insert(u_old);
                    }
                    logger::log(logger::INFO) << "Generated " << U_fuzz_delete.size() 
                        << " old fuzzy indices to delete" << std::endl;
                }
                
                // Step 9: 为每个模糊变体生成链接令牌（基于新状态）
                std::set<std::string> U_fuzz; // 存储模糊变体的索引地址
                
                // 【DEBUG】输出新状态用于验证
                logger::log(logger::INFO) << "[DEBUG] Using st_c_plus_1 for fuzzy variants: " 
                    << Util::str2hex(st_c_plus_1.substr(0, 8)) << std::endl;
                
                for (const std::string& w_prime : fuzzy_set) {
                    if (w_prime == w) continue; // 跳过精确关键词本身
                    
                    // 生成模糊变体的加密令牌 t_w'
                    std::string tw_prime = gen_enc_token(w_prime);
                    
                    // 【修正】计算模糊变体的索引地址：u_i = H1(t_w' || st_new)
                    // 模糊变体使用精确关键词更新后的新状态 st_{c+1}
                    std::string u_w_prime = Util::H1(tw_prime + st_c_plus_1);
                    
                    // 【DEBUG】输出第一个变体的详细信息
                    if (U_fuzz.empty()) {
                        logger::log(logger::INFO) << "[DEBUG] First fuzzy variant '" << w_prime 
                            << "': tw'=" << Util::str2hex(tw_prime.substr(0, 8))
                            << ", u_i=" << Util::str2hex(u_w_prime.substr(0, 8)) << std::endl;
                    }
                    
                    U_fuzz.insert(u_w_prime);
                }
                
                // Step 10: 为每个模糊变体创建链接消息（基于新状态）
                for (const std::string& u_i : U_fuzz) {
                    if (u_i != u) {  // 只有当模糊地址不等于精确地址时才创建链接
                        UpdateRequestMessage fuzzy_msg;
                        fuzzy_msg.set_l(u_i);        // 模糊变体的索引地址
                        fuzzy_msg.set_e(u);          // 链接到精确关键词的地址
                        fuzzy_msg.set_counter(1);    // 标记为模糊变体链接
                        messages.push_back(fuzzy_msg);
                        
                        logger::log(logger::INFO) << "Generated fuzzy link: u_i=" 
                            << Util::str2hex(u_i.substr(0, 8)) << " -> u(full)=" 
                            << Util::str2hex(u) << std::endl;
                    }
                }
                
                // Step 11: 为旧的模糊变体创建删除消息
                for (const std::string& u_old : U_fuzz_delete) {
                    // 使用 counter=2 标记为删除操作
                    UpdateRequestMessage delete_msg;
                    delete_msg.set_l(u_old);     // 旧模糊索引地址
                    delete_msg.set_e("");         // 删除操作不需要e
                    delete_msg.set_counter(2);   // 标记为删除操作
                    messages.push_back(delete_msg);
                    
                    logger::log(logger::INFO) << "Generated delete request for old fuzzy link: u_old=" 
                        << Util::str2hex(u_old.substr(0, 8)) << std::endl;
                }
                
                logger::log(logger::INFO) << "Total update messages: " << messages.size() 
                    << " (1 exact + " << (U_fuzz.size() - 1) << " fuzzy links + " 
                    << U_fuzz_delete.size() << " deletes)" << std::endl;
                
            } catch (const std::exception &e) {
                std::cerr << "Error in gen_fuzzy_update_tokens: " << e.what() << std::endl;
                throw;
            }
            
            return messages;
        }

        UpdateRequestMessage gen_update_request(std::string op, std::string w, std::string ind, int counter) {
            try {
                std::string enc_token;
                UpdateRequestMessage msg;

                std::string kw, tw, l, e;
                // get update time of `w` for `node`
                size_t sc, uc;
                uc = get_update_time(w);
                sc = get_search_time(w);
                tw = gen_enc_token(w);
                std::string payload = build_payload(op, ind, "");
                l = Util::H1(tw + std::to_string(uc + 1));
                e = Util::Xor(payload, Util::H2(tw + std::to_string(uc + 1)));
                msg.set_l(l);
                msg.set_e(e);
                msg.set_counter(counter);
                set_update_time(w, uc + 1); // TODO
                return msg;
            }
            catch (const CryptoPP::Exception &e) {
                std::cerr << "in gen_update_request() " << e.what() << std::endl;
                exit(1);
            }
            catch (const std::exception &e) {
                std::cerr << "in gen_update_request() " << e.what() << std::endl;
                exit(1);
            }
        }

        UpdateRequestMessage gen_update_request(std::string op, std::string w, std::string ind) {
            try {
                std::string enc_token;
                UpdateRequestMessage msg;

                std::string kw, tw, l, e;
                // get update time of `w` for `node`
                size_t sc, uc;
                uc = get_update_time(w);
                sc = get_search_time(w);
                tw = gen_enc_token(w);
                l = Util::H1(tw + std::to_string(uc + 1));
                e = Util::Xor(op + ind, Util::H2(tw + std::to_string(uc + 1)));
                msg.set_l(l);
                msg.set_e(e);
                msg.set_counter(0);
                set_update_time(w, uc + 1); // TODO
                return msg;
            }
            catch (const CryptoPP::Exception &e) {
                std::cerr << "in gen_update_request() " << e.what() << std::endl;
                exit(1);
            }
            catch (const std::exception &e) {
                std::cerr << "in gen_update_request() " << e.what() << std::endl;
                exit(1);
            }
        }
        
        UpdateRequestMessage gen_update_request(std::string op, std::string w, std::string ind, std::string pos) {
            try {
                std::string enc_token;
                UpdateRequestMessage msg;

                std::string kw, tw, l, e;
                // get update time of `w` for `node`
                size_t sc, uc;
                uc = get_update_time(w);
                sc = get_search_time(w);
                tw = gen_enc_token(w);
                
                std::string payload = build_payload(op, ind, pos);
                
                l = Util::H1(tw + std::to_string(uc + 1));
                e = Util::Xor(payload, Util::H2(tw + std::to_string(uc + 1)));
                msg.set_l(l);
                msg.set_e(e);
                msg.set_counter(0);
                set_update_time(w, uc + 1); // TODO
                return msg;
            }
            catch (const CryptoPP::Exception &e) {
                std::cerr << "in gen_update_request() " << e.what() << std::endl;
                exit(1);
            }
        }
        

        void gen_search_token(std::string w, std::string &kw, std::string &tw, size_t &uc) {
            try {
                // get update time of
                int sc;
                uc = get_update_time(w);
                sc = get_search_time(w);
                tw = gen_enc_token(w);
                if (uc != 0) kw = gen_enc_token(tw + std::to_string(uc));
                else kw = gen_enc_token(tw + "cache");
                //else kw = "";
            } catch (const CryptoPP::Exception &e) {
                std::cerr << "in gen_search_token() " << e.what() << std::endl;
                exit(1);
            }
        }


        // 客户端RPC通信部分
        std::string search(const std::string w) {
            logger::log(logger::INFO) << "client search(const std::string w):  " << std::endl;
            std::string kw, tw;
            size_t uc;
            gen_search_token(w, kw, tw, uc);
            search(kw, tw, uc);
            // update `sc` and `uc`
            increase_search_time(w);
            //set_update_time(w, 0);
            return "OK";
        }

        std::string search(const std::string kw, const std::string tw, int uc) {
            // request包含 enc_token 和 st
            SearchRequestMessage request;
            request.set_kw(kw);
            request.set_tw(tw);
            request.set_uc(uc);
            // Context for the client. It could be used to convey extra information to the server and/or tweak certain RPC behaviors.
            ClientContext context;
            // 执行RPC操作，返回类型为 std::unique_ptr<ClientReaderInterface<SearchReply>>
            std::unique_ptr <ClientReaderInterface<SearchReply>> reader = stub_->search(&context, request);
            // 读取返回列表
            int counter = 0;
            SearchReply reply;
            while (reader->Read(&reply)) {
                logger::log(logger::INFO) << reply.ind() << std::endl;
                counter++;
            }
            logger::log(logger::INFO) << " search result: " << counter << std::endl;
            return "OK";
        }

        /**
         * Algorithm 3 - 模糊搜索（Fuzzy Search with Forward Privacy）
         * @param w 搜索关键词（可能有拼写错误）
         * @return 搜索状态
         */
        Status fuzzy_search(const std::string& w) {
            logger::log(logger::INFO) << "client fuzzy_search: keyword=" << w << std::endl;
            
            try {
                // Step 1: 生成搜索关键词的模糊变体集合（编辑距离 ≤ 1）
                std::set<std::string> W_fuzz = FuzzyKeywordGenerator::generateFuzzySet(w, 1);
                logger::log(logger::INFO) << "Generated " << W_fuzz.size() 
                    << " fuzzy variants for '" << w << "'" << std::endl;
                
                // Step 2: 获取 Σ 中所有精确关键词的最新状态
                auto all_states = chain_state_mgr.getAllStates();
                size_t L = all_states.size();  // 状态数组中的状态数量
                
                if (L == 0) {
                    logger::log(logger::INFO) << "No states in Σ, returning empty result" << std::endl;
                    return Status::OK;
                }
                
                logger::log(logger::INFO) << "State array Σ contains " << L 
                    << " exact keywords" << std::endl;
                
                // Step 3: 分配数组 HS[1..L] 和 TW[1..L]
                std::vector<std::string> HS(L);   // H2(st_i) 用于链回溯
                std::vector<std::string> TW(L);   // F(k_s, h(w)) 用于查找
                
                // Step 4: 构建 Trapdoor 矩阵 U[L][|W_fuzz|]
                std::vector<std::vector<std::string>> U(L);
                
                size_t i = 0;
                for (const auto& state_pair : all_states) {
                    const std::string& exact_keyword = state_pair.first;  // Σ中的精确关键词
                    const ChainState& state = state_pair.second;
                    std::string st_i = state.state_value;
                    
                    // 计算 HS[i] = H2(st_i)
                    HS[i] = Util::H2(st_i);
                    
                    // 计算 TW[i] = F(k_s, h(exact_keyword))
                    // 注意：必须使用该层对应的精确关键词，用于链回溯时解密
                    TW[i] = gen_enc_token(exact_keyword);
                    
                    logger::log(logger::INFO) << "Layer " << i << ": keyword='" << exact_keyword 
                        << "', state=" << Util::str2hex(st_i.substr(0, 8)) << std::endl;
                    logger::log(logger::INFO) << "  Full state(hex)=" << Util::str2hex(st_i) << std::endl;
                    
                    // 对每个模糊变体生成陷门
                    U[i].reserve(W_fuzz.size());
                    for (const std::string& w_prime : W_fuzz) {
                        // t_w' = F(k_s, h(w'))
                        std::string tw_prime = gen_enc_token(w_prime);
                        
                        // U[i][j] = H1(t_w' || st_i)
                        std::string u_ij = Util::H1(tw_prime + st_i);
                        U[i].push_back(u_ij);
                    }
                    
                    logger::log(logger::INFO) << "Generated " << U[i].size() 
                        << " trapdoors for state " << i+1 << std::endl;
                    
                    i++;
                }
                
                // Step 5: 构建 RPC 请求消息
                FuzzyKeywordRequest keyword_request;
                
                for (size_t i = 0; i < L; i++) {
                    TrapDoorLayer* layer = keyword_request.add_layers();
                    layer->set_hs(HS[i]);
                    layer->set_tw(TW[i]);
                    
                    for (const std::string& trapdoor : U[i]) {
                        layer->add_trapdoors(trapdoor);
                    }
                }
                
                // Step 6: 构建短语搜索请求（单关键词短语）
                FuzzyPhraseSearchRequest request;
                *request.add_keywords() = keyword_request;
                
                // 添加 P3 位置验证参数（用于短语搜索）
                if (pos_enc_initialized) {
                    std::string enc_one = pos_enc.encrypt_position(PositionInfo(1, 0));
                    std::string lambda_p = pos_enc.generate_lambda_p_bytes();
                    request.set_c(enc_one);
                    request.set_psi(lambda_p);
                }
                
                // Step 7: 发送请求到服务器并接收结果
                ClientContext context;
                std::unique_ptr<ClientReaderInterface<PhraseSearchReply>> reader = 
                    stub_->fuzzy_phrase_search(&context, request);
                
                int result_count = 0;
                PhraseSearchReply reply;
                logger::log(logger::INFO) << "Receiving search results from server:" << std::endl;
                
                while (reader->Read(&reply)) {
                    std::string doc_id = reply.ind();
                    
                    // 清理doc_id：去除填充字符
                    size_t null_pos = doc_id.find('\0');
                    if (null_pos != std::string::npos) {
                        doc_id = doc_id.substr(0, null_pos);
                    }
                    
                    logger::log(logger::INFO) << "  Document: " << doc_id << std::endl;
                    result_count++;
                }
                
                Status status = reader->Finish();
                
                if (status.ok()) {
                    logger::log(logger::INFO) << "Fuzzy search completed successfully!" << std::endl;
                    logger::log(logger::INFO) << "Total results: " << result_count << " documents" << std::endl;
                } else {
                    logger::log(logger::ERROR) << "Fuzzy search failed: " << status.error_message() << std::endl;
                }
                
                return status;
                
            } catch (const std::exception& e) {
                logger::log(logger::ERROR) << "Error in fuzzy_search: " << e.what() << std::endl;
                return Status::CANCELLED;
            }
        }

        /**
         * 多关键词模糊短语搜索
         * @param keywords 关键词列表
         * @param verify_positions 是否验证位置连续性
         * @return Status
         */
        Status fuzzy_phrase_search(const std::vector<std::string>& keywords, bool verify_positions = false) {
            logger::log(logger::INFO) << "client fuzzy_phrase_search: " << keywords.size() << " keywords" << std::endl;
            
            if (keywords.empty()) {
                logger::log(logger::ERROR) << "Empty keyword list" << std::endl;
                return Status::CANCELLED;
            }
            
            try {
                ClientContext context;
                FuzzyPhraseSearchRequest request;
                
                // 为每个关键词生成模糊搜索请求
                for (const std::string& w : keywords) {
                    logger::log(logger::INFO) << "  Generating trapdoors for keyword: " << w << std::endl;
                    
                    // 生成模糊变体
                    std::set<std::string> fuzzy_set = FuzzyKeywordGenerator::generateFuzzySet(w, 1);
                    std::vector<std::string> W_fuzz(fuzzy_set.begin(), fuzzy_set.end());
                    logger::log(logger::INFO) << "  Generated " << W_fuzz.size() << " fuzzy variants" << std::endl;
                    
                    // 获取所有状态
                    auto all_states = chain_state_mgr.getAllStates();
                    size_t L = all_states.size();
                    
                    if (L == 0) {
                        logger::log(logger::ERROR) << "State array Σ is empty! No keywords have been updated yet." << std::endl;
                        return Status::CANCELLED;
                    }
                    
                    // 创建FuzzyKeywordRequest
                    FuzzyKeywordRequest* keyword_req = request.add_keywords();
                    
                    // 为每个状态层生成陷门
                    int layer_idx = 0;
                    for (const auto& state_pair : all_states) {
                        const std::string& exact_keyword = state_pair.first;
                        const ChainState& state = state_pair.second;
                        std::string st_i = state.state_value;
                        
                        // 创建Layer
                        TrapDoorLayer* layer = keyword_req->add_layers();
                        
                        // HS[i] = H2(st_i)
                        layer->set_hs(Util::H2(st_i));
                        
                        // TW[i] = F(k_s, h(exact_keyword))
                        layer->set_tw(gen_enc_token(exact_keyword));
                        
                        // 为每个模糊变体生成陷门 U[i][j]
                        for (const std::string& w_prime : W_fuzz) {
                            std::string tw_prime = gen_enc_token(w_prime);
                            std::string u_ij = Util::H1(tw_prime + st_i);
                            layer->add_trapdoors(u_ij);
                        }
                        
                        layer_idx++;
                    }
                }
                
                // 如果需要验证位置连续性，添加P3参数
                if (verify_positions && pos_enc_initialized) {
                    logger::log(logger::INFO) << "  Adding position verification parameters" << std::endl;
                    
                    // 设置分散因子和E(1)
                    std::string psi = pos_enc.generate_lambda_p_bytes();
                    std::string enc_one = pos_enc.encrypt_position(PositionInfo(1, 0));
                    
                    request.set_psi(psi);
                    request.set_c(enc_one);
                } else {
                    logger::log(logger::INFO) << "  Position verification disabled" << std::endl;
                }
                
                // 发送请求并接收结果
                std::unique_ptr<ClientReaderInterface<PhraseSearchReply>> reader = 
                    stub_->fuzzy_phrase_search(&context, request);
                
                int result_count = 0;
                PhraseSearchReply reply;
                logger::log(logger::INFO) << "Receiving search results from server:" << std::endl;
                
                while (reader->Read(&reply)) {
                    std::string doc_id = reply.ind();
                    
                    // 清理doc_id：去除填充字符
                    size_t null_pos = doc_id.find('\0');
                    if (null_pos != std::string::npos) {
                        doc_id = doc_id.substr(0, null_pos);
                    }
                    
                    logger::log(logger::INFO) << "  Document: " << doc_id << std::endl;
                    result_count++;
                }
                
                Status status = reader->Finish();
                
                if (status.ok()) {
                    logger::log(logger::INFO) << "Fuzzy phrase search completed successfully!" << std::endl;
                    logger::log(logger::INFO) << "Total results: " << result_count << " documents" << std::endl;
                } else {
                    logger::log(logger::ERROR) << "Fuzzy phrase search failed: " << status.error_message() << std::endl;
                }
                
                return status;
                
            } catch (const std::exception& e) {
                logger::log(logger::ERROR) << "Error in fuzzy_phrase_search: " << e.what() << std::endl;
                return Status::CANCELLED;
            }
        }


        /**
         * update the database, w is the keyword and ind in the identifier
         *
         * @param op operate, 1 stand for add
         * @param w the keyword
         * @param ind the identifier of file
         * @return the status of update operation, to represents whether it is success
         */
        Status update(std::string op, std::string w, std::string ind) {
            logger::log(logger::INFO) << "client update(op, w, ind):  " << std::endl;
            ClientContext context;
            ExecuteStatus exec_status;
            std::string l, e;
            gen_update_token(op, w, ind, l, e); // update(op, w, ind, _l, _e);
            UpdateRequestMessage update_request;
            update_request.set_l(l);
            update_request.set_e(e);
            Status status = stub_->update(&context, update_request, &exec_status);
            return status;
        }
        
        /**
         * Algorithm 2 Update - 单条模糊更新（生成令牌 + 发送服务器）
         * @param op 操作类型 (1=add)
         * @param w 精确关键词
         * @param ind 文档标识符
         * @param loc 位置信息
         * @return 更新操作状态
         */
        Status fuzzy_update(std::string op, std::string w, std::string ind, const PositionInfo& loc) {
            logger::log(logger::INFO) << "client fuzzy_update: keyword=" << w 
                                       << ", ind=" << ind << std::endl;
            
            try {
                // Step 1: 生成模糊更新令牌（包含精确 + 模糊变体）
                std::vector<UpdateRequestMessage> messages = 
                    gen_fuzzy_update_tokens(op, w, ind, loc);
                
                logger::log(logger::INFO) << "Generated " << messages.size() 
                    << " update messages for '" << w << "'" << std::endl;
                
                // Step 2: 通过批量更新接口发送所有消息到服务器
                ClientContext context;
                ExecuteStatus exec_status;
                std::unique_ptr<ClientWriterInterface<UpdateRequestMessage>> writer(
                    stub_->batch_update(&context, &exec_status));
                
                // Step 3: 发送所有消息（1个精确 + N-1个模糊链接）
                for (const auto& msg : messages) {
                    if (!writer->Write(msg)) {
                        logger::log(logger::ERROR) << "Failed to write message to server" << std::endl;
                        return Status::CANCELLED;
                    }
                }
                
                // Step 4: 完成发送
                writer->WritesDone();
                Status status = writer->Finish();
                
                if (status.ok()) {
                    logger::log(logger::INFO) << "Fuzzy update completed: " << messages.size() 
                        << " messages sent to server" << std::endl;
                } else {
                    logger::log(logger::ERROR) << "Fuzzy update failed: " 
                        << status.error_message() << std::endl;
                }
                
                return status;
                
            } catch (const std::exception& e) {
                logger::log(logger::ERROR) << "Error in fuzzy_update: " << e.what() << std::endl;
                return Status::CANCELLED;
            }
        }

        /**
         * update the database, w is the keyword, and N_entries is the number of documents containing w
         * @param keyword the keyword
         * @param N_entries the number of documents containing w
         * @return the status of update operation, to represents whether it is success
         */
        Status batch_update(std::string keyword, size_t N_entries) {
            logger::log(logger::INFO) << "client batch_update(std::string keyword, size_t N_entries)" << std::endl;
            //std::string id_string = std::to_string(thread_id);
            CryptoPP::AutoSeededRandomPool prng;
            int ind_len = AES::BLOCKSIZE / 2; // AES::BLOCKSIZE = 16
            byte tmp[ind_len];
            // for gRPC
            UpdateRequestMessage request;
            ClientContext context;
            ExecuteStatus exec_status;
            std::unique_ptr <ClientWriterInterface<UpdateRequestMessage>> writer(
                    stub_->batch_update(&context, &exec_status));
            for (size_t i = 0; i < N_entries; i++) {
                prng.GenerateBlock(tmp, sizeof(tmp));
                std::string ind = /*Util.str2hex*/(std::string((const char *) tmp, ind_len));
                writer->Write(gen_update_request("1", keyword, ind));
            }
            // now tell server we have finished
            writer->WritesDone();
            Status status = writer->Finish();
            if (status.ok()) {
                //set_update_time(keyword, get_update_time(keyword) + N_entries);
                std::string log = "Random DB generation: completed: " + std::to_string(N_entries) + " keyword-filename";
                logger::log(logger::INFO) << log << std::endl;
            }
            return status;
        }
        
        /**
         * update the database with position information, w is the keyword, and N_entries is the number of documents containing w
         * @param keyword the keyword
         * @param N_entries the number of documents containing w
         * @return the status of update operation, to represents whether it is success
         */
        Status batch_update_with_position(std::string keyword, size_t N_entries) {
            logger::log(logger::INFO) << "client batch_update_with_position(std::string keyword, size_t N_entries)" << std::endl;
            CryptoPP::AutoSeededRandomPool prng;
            int ind_len = AES::BLOCKSIZE / 2; // AES::BLOCKSIZE = 16
            byte tmp[ind_len];
            // for gRPC
            UpdateRequestMessage request;
            ClientContext context;
            ExecuteStatus exec_status;
            std::unique_ptr <ClientWriterInterface<UpdateRequestMessage>> writer(
                    stub_->batch_update(&context, &exec_status));
            P3PositionEncryption pos_enc;
            pos_enc.initialize(CryptoPP::Integer::Zero(), CryptoPP::Integer::Zero());
            for (size_t i = 0; i < N_entries; i++) {
                prng.GenerateBlock(tmp, sizeof(tmp));
                std::string ind = std::string((const char *) tmp, ind_len);
                uint32_t location = static_cast<uint32_t>(i + 1);
                PositionInfo pos_info(location, static_cast<uint32_t>(i));
                std::string encrypted_pos = pos_enc.encrypt_position(pos_info);
                writer->Write(gen_update_request("1", keyword, ind, encrypted_pos));
            }
            // now tell server we have finished
            writer->WritesDone();
            Status status = writer->Finish();
            if (status.ok()) {
                std::string log = "Random DB generation with position: completed: " + std::to_string(N_entries) + " keyword-filename-position";
                logger::log(logger::INFO) << log << std::endl;
            }
            return status;
        }
        
        /**
         * Algorithm 2 Update - 批量更新（支持模糊搜索和位置加密）
         * @param keyword 精确关键词
         * @param N_entries 文档数量
         * @return 更新状态
         */
        Status batch_fuzzy_update(std::string keyword, size_t N_entries) {
            logger::log(logger::INFO) << "client batch_fuzzy_update: keyword=" << keyword 
                                       << ", N_entries=" << N_entries << std::endl;
            
            CryptoPP::AutoSeededRandomPool prng;
            int ind_len = AES::BLOCKSIZE / 2;
            byte tmp[ind_len];
            
            ClientContext context;
            ExecuteStatus exec_status;
            std::unique_ptr<ClientWriterInterface<UpdateRequestMessage>> writer(
                stub_->batch_update(&context, &exec_status));
            
            size_t total_messages = 0;
            
            for (size_t i = 0; i < N_entries; i++) {
                // 生成随机文档 ID
                prng.GenerateBlock(tmp, sizeof(tmp));
                std::string ind = std::string((const char*)tmp, ind_len);
                
                // 生成随机位置信息
                uint32_t location = static_cast<uint32_t>(i + 1);
                uint32_t doc_id = static_cast<uint32_t>(prng.GenerateWord32() % 1000);
                PositionInfo pos_info(location, doc_id);
                
                // 使用 Algorithm 2 生成更新令牌（包含模糊变体）
                std::vector<UpdateRequestMessage> messages = 
                    gen_fuzzy_update_tokens("1", keyword, ind, pos_info);
                
                // 发送所有消息（精确关键词 + 模糊变体链接）
                for (const auto& msg : messages) {
                    writer->Write(msg);
                    total_messages++;
                }
            }
            
            writer->WritesDone();
            Status status = writer->Finish();
            
            if (status.ok()) {
                logger::log(logger::INFO) << "Fuzzy update completed: " << N_entries 
                    << " entries, " << total_messages << " total messages" << std::endl;
            }
            
            return status;
        }
        
        /**
         * 短语搜索：搜索包含多个连续关键词的精确短语
         * @param keywords 关键词列表（按顺序）
         * @return 搜索结果状态
         */
        Status phrase_search(const std::vector<std::string>& keywords) {
            logger::log(logger::INFO) << "client phrase_search with " << keywords.size() << " keywords" << std::endl;
            
            if (keywords.empty()) {
                logger::log(logger::ERROR) << "Empty keywords list for phrase search" << std::endl;
                return Status::CANCELLED;
            }
            
            try {
                // 创建P3位置加密实例
                P3PositionEncryption pos_enc;
                CryptoPP::Integer p(1009);  // 示例素数
                CryptoPP::Integer q(1013);  // 示例素数
                pos_enc.initialize(p, q);
                
                // 生成C = E(1)和ψ = λ^p
                std::string C = pos_enc.encrypt_position(PositionInfo(1, 0));
                std::string psi = pos_enc.generate_lambda_p_bytes();
                
                // 为每个关键词生成搜索令牌
                PhraseSearchRequest request;
                for (const std::string& keyword : keywords) {
                    PhraseKeywordToken token;
                    std::string kw, tw;
                    size_t uc;
                    gen_search_token(keyword, kw, tw, uc);
                    
                    token.set_kw(kw);
                    token.set_tw(tw);
                    token.set_uc(uc);
                    
                    request.add_tokens()->CopyFrom(token);
                    
                    // 更新搜索时间
                    increase_search_time(keyword);
                }
                
                request.set_c(C);
                request.set_psi(psi);
                
                // 发送短语搜索请求
                ClientContext context;
                std::unique_ptr<ClientReaderInterface<PhraseSearchReply>> reader = 
                    stub_->phrase_search(&context, request);
                
                // 读取搜索结果
                int counter = 0;
                PhraseSearchReply reply;
                while (reader->Read(&reply)) {
                    logger::log(logger::INFO) << "Phrase search result: " << reply.ind() << std::endl;
                    counter++;
                }
                
                logger::log(logger::INFO) << "Phrase search completed: " << counter << " results" << std::endl;
                return Status::OK;
                
            } catch (const std::exception& e) {
                std::cerr << "Error in phrase_search: " << e.what() << std::endl;
                return Status::CANCELLED;
            }
        }
        
        /**
         * 手动触发服务器端数据库压缩
         * 用于实验前统一数据库状态
         */
        Status trigger_compaction() {
            try {
                logger::log(logger::INFO) << "Triggering manual compaction on server..." << std::endl;
                
                google::protobuf::Empty request;
                ExecuteStatus response;
                ClientContext context;
                
                Status status = stub_->compact_db(&context, request, &response);
                
                if (status.ok() && response.status()) {
                    logger::log(logger::INFO) << "Manual compaction completed successfully" << std::endl;
                    return Status::OK;
                } else {
                    logger::log(logger::ERROR) << "Manual compaction failed" << std::endl;
                    return Status::CANCELLED;
                }
                
            } catch (const std::exception& e) {
                std::cerr << "Error in trigger_compaction: " << e.what() << std::endl;
                return Status::CANCELLED;
            }
        }
        
    private:
        /**
         * 生成短语搜索的C = E(1)
         */
        std::string generate_phrase_search_c(P3PositionEncryption& pos_enc) {
            PositionInfo pos_one(1, 0);
            return pos_enc.encrypt_position(pos_one);
        }
        
        /**
         * 生成短语搜索的ψ = λ^p
         */
        std::string generate_phrase_search_psi(P3PositionEncryption& pos_enc) {
            return pos_enc.generate_lambda_p_bytes();
        }

        std::string build_payload(const std::string& op,
                                  const std::string& ind,
                                  const std::string& pos_data) {
            std::string op_fixed = op.substr(0, 1);
            if (op_fixed.empty()) op_fixed = "\x01";
            std::string ind_fixed = ind;
            if (ind_fixed.size() < 7) ind_fixed.resize(7, '\0');
            if (ind_fixed.size() > 7) ind_fixed = ind_fixed.substr(0, 7);
            if (pos_data.size() > 0xFFFF) throw std::runtime_error("position data too long");
            std::string len_bytes(2, '\0');
            len_bytes[0] = static_cast<char>((pos_data.size() >> 8) & 0xFF);
            len_bytes[1] = static_cast<char>(pos_data.size() & 0xFF);
            return op_fixed + ind_fixed + len_bytes + pos_data;
        }
    };

} // namespace DistSSE

#endif // DISTSSE_CLIENT_H

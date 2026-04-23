/*
 * Created by Xiangfu Song on 10/21/2016.
 * Email: bintasong@gmail.com
 * 
 */
#ifndef DISTSSE_SERVER_H
#define DISTSSE_SERVER_H
#include <grpc++/grpc++.h>
#include "DistSSE.grpc.pb.h"
#include "DistSSE.Util.h"
#include "DistSSE.position_encryption.h"
#include "logger.h"
#include "thread_pool.h"
#include <unordered_set>
#define min(x, y) ( (x) < (y) ? (x) : (y) )
#define max(x, y) ( (x) < (y) ? (y) : (x) )

using grpc::Server;
using grpc::ServerBuilder;
using grpc::ServerContext;
using grpc::ServerReader;
using grpc::ServerWriter;
using grpc::Status;

namespace DistSSE {
    class DistSSEServiceImpl final : public RPC::Service {
    private:
        static rocksdb::DB *ss_db;
        // static rocksdb::DB* ss_db_read;
        static rocksdb::DB *cache_db;
        int MAX_THREADS;
        static std::mutex result_mtx;
        //static std::mutex cache_write_mtx;
    public:
        DistSSEServiceImpl(const std::string db_path, std::string cache_path, int concurrent) {
            signal(SIGINT, abort);
            rocksdb::Options options;
            options.create_if_missing = true;
            Util::set_db_common_options(options);
            // options.use_fsync = true;
            rocksdb::Status s1 = rocksdb::DB::Open(options, db_path, &ss_db);
            // rocksdb::Status s2 = rocksdb::DB::OpenForReadOnly(options, db_path, &ss_db_read);
            // set options for merge operation
            rocksdb::Options simple_options;
            simple_options.create_if_missing = true;
            simple_options.merge_operator.reset(new rocksdb::StringAppendOperator());
            simple_options.use_fsync = true;
            rocksdb::Status s3 = rocksdb::DB::Open(simple_options, cache_path, &cache_db);
            if (!s1.ok()) {
                std::cerr << "open ssdb error:" << s1.ToString() << std::endl;
            }
            // assert(s2.ok());
            assert(s3.ok());
            MAX_THREADS = concurrent; //std::thread::hardware_concurrency();
        }
        static void abort(int signum) {
            delete ss_db;
            delete cache_db;
            logger::log(logger::INFO) << "abort: " << signum << std::endl;
            exit(signum);
        }
        static int store(rocksdb::DB *&db, const std::string l, const std::string e) {
            //logger::log(logger::INFO) << "store: "<< std::endl;
            rocksdb::Status s;
            rocksdb::WriteOptions write_option = rocksdb::WriteOptions();
            // write_option.sync = true;
            // write_option.disableWAL = false;
            {
                //std::lock_guard<std::mutex> lock(ssdb_write_mtx);
                s = db->Put(write_option, l, e);
            }
            assert(s.ok());
            if (s.ok()) return 0;
            else {
                //std::cerr << std::to_string(s) << std::endl;
                return -1;
            }
        }
        static std::string get(rocksdb::DB *&db, const std::string l) {
            std::string tmp;
            rocksdb::Status s;
            //redo:
            {
                //std::lock_guard<std::mutex> lock(ssdb_write_mtx);
                s = db->Get(rocksdb::ReadOptions(), l, &tmp);
            }
            //if (!s.ok())	std::cerr << "in get() " << s.ToString()<<", tmp: "<< tmp << std::endl;
            return tmp;
        }

        static bool get(rocksdb::DB *&db, const std::string l, std::string &e) {
            rocksdb::Status s;
            {
                //std::lock_guard<std::mutex> lock(ssdb_write_mtx);
                s = db->Get(rocksdb::ReadOptions(), l, &e);
            }
            return s.ok();
        }

        static int merge(rocksdb::DB *&db, const std::string l, const std::string append_str) {
            int status = -1;
            try {
                rocksdb::WriteOptions write_option = rocksdb::WriteOptions();
                write_option.sync = true;
                rocksdb::Status s;
                {
                    //std::lock_guard<std::mutex> lock(cache_write_mtx);
                    s = db->Delete(write_option, l);
                    s = db->Put(write_option, l, append_str);
                }
                if (s.ok()) status = 0;
            } catch (std::exception &e) {
                std::cerr << "in append_cache() " << e.what() << std::endl;
                exit(1);
            }
            return status;
        }

        static int delete_entry(rocksdb::DB *&db, const std::string l) {
            int status = -1;
            try {
                rocksdb::WriteOptions write_option = rocksdb::WriteOptions();
                //write_option.sync = true;
                rocksdb::Status s;
                s = db->Delete(write_option, l);
                if (s.ok()) status = 0;
            } catch (std::exception &e) {
                std::cerr << "in delete_entry() " << e.what() << std::endl;
                exit(1);
            }
            return status;
        }

        static void search_log(std::string kw, double search_time, int result_size) {
            // std::ofstream out( "search.slog", std::ios::out|std::ios::app);
            CryptoPP::byte k_s[17] = "0123456789abcdef";
            CryptoPP::byte iv_s[17] = "0123456789abcdef";

            std::string keyword = Util::dec_token(k_s, AES128_KEY_LEN, iv_s, kw);

            std::string word = keyword == "" ? "cached" : keyword;
            double per_entry_time = result_size == 0 ? search_time : (search_time / result_size);
            std::cout << Util::str2hex(word) + "\t" + std::to_string(result_size) + "\t" + std::to_string(search_time) + " ms\t" +
                         std::to_string(per_entry_time)+" ms" << std::endl;

            DistSSE::logger::log_benchmark() << Util::str2hex(word) + "\t" + std::to_string(result_size) + "\t" + std::to_string(search_time) + " ms\t" +
                                                std::to_string(per_entry_time)+" ms" << std::endl;
        }

        static void parse(std::string str, std::string &op, std::string &ind) {
            op = str.substr(0, 1);
            ind = str.substr(1, 7);
        }
        
        static void parse(std::string str, std::string &op, std::string &ind, std::string &pos) {
            if (str.size() < 9) {
                op = str.substr(0, 1);
                ind = str.substr(1, std::min<size_t>(7, str.size() > 1 ? str.size() - 1 : 0));
                pos.clear();
                return;
            }
            op = str.substr(0, 1);
            ind = str.substr(1, 7);
            size_t len_index = 8;
            unsigned char high = static_cast<unsigned char>(str[len_index]);
            unsigned char low = static_cast<unsigned char>(str[len_index + 1]);
            size_t pos_len = (static_cast<size_t>(high) << 8) | static_cast<size_t>(low);
            size_t start = len_index + 2;
            if (start + pos_len > str.size()) pos_len = str.size() - start;
            pos = str.substr(start, pos_len);
        }
        
        // 基于P3方案的位置信息解析
        static void parse_p3(std::string str, std::string &op, std::string &ind, std::string &encrypted_pos) {
            parse(str, op, ind, encrypted_pos);
        }
        
        // 解密位置信息（基于P3方案）
        static PositionInfo decrypt_position_p3(const std::string& encrypted_pos) {
            try {
                // 创建P3位置加密实例
                P3PositionEncryption pos_enc;
                CryptoPP::Integer p(1009);  // 示例素数
                CryptoPP::Integer q(1013);  // 示例素数
                pos_enc.initialize(p, q);
                
                // 解密位置信息
                return pos_enc.decrypt_position(encrypted_pos);
            } catch (const std::exception& e) {
                std::cerr << "Error in decrypt_position_p3: " << e.what() << std::endl;
                return PositionInfo();
            }
        }
        static void search_task(std::string kw, int begin, int max, int step, std::set <std::string> *result_set) {
            std::string ind, op, pos;
            std::string l, e, value;

            bool flag = false;
            for (int i = begin; i <= max; i += step) {

                l = Util::H1(kw + std::to_string(i));
                e = get(ss_db, l);
                if (e.compare("") == 0) {
                    logger::log(logger::ERROR) << "ERROR in search, null str found: " << l << l.length() << std::endl;
                    continue;
                }

                value = Util::Xor(e, Util::H2(kw + std::to_string(i)));

                parse(value, op, ind, pos);

                {
                    std::lock_guard <std::mutex> lock(result_mtx);
                    if (op == "1") {
                        // 将位置信息也包含在结果中
                        std::string result_entry = Util::str2hex(ind) + "|" + Util::str2hex(pos);
                        result_set->insert(result_entry);
                    }
                    // else result_set->erase(ind);
                    // if (i % 1000 == 0) logger::log(logger::INFO) << "Thread ID: " << threadID << ", searched: " << i << "\n" <<std::flush;
                }

                //  int s = delete_entry(ss_db, l);
            }
        }


        static void search_single(std::string tw, std::string kw, int max, std::unordered_set <std::string> &cache_ID,
                                  std::unordered_set <std::string> &update_ID, std::string &cache_string,
                                  std::string &update_string) {
            std::string l, e, ind, op, pos, value;
            // std::string cache_string, update_string;
            std::mutex res_mutex;

            auto read_cache_job = [&tw, &cache_ID, &cache_string]() {
                cache_string = get(cache_db, tw);

                //res_mutex.lock();
                Util::split(cache_string, '|', cache_ID);//TODO
                //res_mutex.unlock();
            };

            std::thread cache_thread(read_cache_job);

            for (int i = 1; i <= max; i++) {

                l = Util::H1(kw + std::to_string(i));

                e = get(ss_db, l);

                if (e.compare("") == 0) {
                    logger::log(logger::ERROR) << "we were supporsed to find something!" << std::endl;
                    continue;
                }

                value = Util::Xor(e, Util::H2(kw + std::to_string(i)));

                parse(value, op, ind, pos);

                if (op == "1") {
                    res_mutex.lock();
                    // 将位置信息也包含在结果中
                    std::string result_entry = Util::str2hex(ind) + "|" + Util::str2hex(pos);
                    update_ID.insert(result_entry);
                    res_mutex.unlock();
                }

                update_string += Util::str2hex(ind) + "|" + Util::str2hex(pos) + "|";
            }

            cache_thread.join();
            //merge(cache_db, tw, cache_string + update_string);

        }

        static void merge(std::set <std::string> &searchResult, std::string &merge_string) {
            for (auto &t : searchResult) {
                merge_string += Util::str2hex(t) + "|";
            }
        }
//
//        void search_parallel_simple(std::string kw, std::string tw, int uc, int fetch_threads,
//                                    std::unordered_set <std::string> &cache_ID,
//                                    std::unordered_set <std::string> &result, std::string &cache_string,
//                                    std::string &result_string) {
//            std::mutex res_mutex;
//            auto fetch_job = [&kw, &tw, &res_mutex, &result, &result_string](int begin, int max, int step) {
//                for (int i = begin; i <= max; i += step) {
//                    std::string st_c_ = tw + "|" + std::to_string(i);
//                    //if (uc != 0) kw = gen_enc_token(w + "|" + std::to_string(uc));
//                    std::string u = Util::H1(st_c_);
//                    std::string e;
//                    bool found = get(ss_db, u, e);
//                    if (found) {
//                        std::string value = Util::Xor(e, Util::H2(st_c_));
//                        std::string op, ind;
//                        parse(value, op, ind);
//
//                        if (step > 1) res_mutex.lock();
//                        result.insert(Util::str2hex(ind));
//                        result_string += Util::str2hex(ind) + "|";
//                        if (step > 1) res_mutex.unlock();
//                    } else {
//                        logger::log(logger::ERROR) << "We were supposed to find something!" << std::endl;
//                    }
//                }
//            };
//
//            get(cache_db, tw, cache_string);
//            //	Util::split(cache_string, '|', cache_ID);
//            std::vector <std::thread> threads;
//
//            for (int i = 1; i <= fetch_threads; i++) { // counter begin from 1 !
//                threads.push_back(std::thread(fetch_job, i, uc, fetch_threads));
//            }
//
//            for (auto &t : threads) {
//                t.join();
//            }
//
//        }
//
//        void search_parallel(std::string kw, std::string tw, int uc, int decrypt_threads,
//                             std::unordered_set <std::string> &cache_ID, std::unordered_set <std::string> &result,
//                             std::string &cache_string, std::string &result_string) {
//            // std::set<std::string> result;
//            //std::string cache_string, result_string;
//
//            std::mutex res_mutex;
//
//            ThreadPool decrypt_pool(decrypt_threads);
//
//            static double time = 0.0;
//
//            auto read_cache_job = [&tw, &cache_ID, &res_mutex, &cache_string]() {
//                cache_string = get(cache_db, tw);
//
//                //res_mutex.lock();
//                Util::split(cache_string, '|', cache_ID); //TODO
//                //res_mutex.unlock();
//            };
//
//            auto decrypt_job = [&result_string, &result, &res_mutex, &decrypt_threads](const std::string st_c_,
//                                                                                       const std::string e) {
//
//                std::string value = Util::Xor(e, Util::H2(st_c_));
//                std::string op, ind;
//                parse(value, op, ind);
//
//                if (decrypt_threads > 1) res_mutex.lock();
//                result.insert(Util::str2hex(ind));
//                result_string += Util::str2hex(ind) + "|";
//                if (decrypt_threads > 1) res_mutex.unlock();
//            };
//
//            auto fetch_job = [&kw, &tw, &decrypt_job, &decrypt_pool](const int begin, const int max, const int step) {
//
//                for (int i = begin; i <= max; i += step) {
//
//                    std::string st_c_ = kw + std::to_string(i);
//                    std::string u = Util::H1(st_c_);
//                    std::string e;
//
//                    bool found = get(ss_db, u, e);
//
//                    if (found) {
//                        decrypt_pool.enqueue(decrypt_job, st_c_, e);
//                    } else {
//                        logger::log(logger::ERROR) << "We were supposed to find something!" << std::endl;
//                    }
//                }
//
//            };
//
//            std::vector <std::thread> threads;
//
//            unsigned n_threads = MAX_THREADS - decrypt_threads;
//
//            threads.push_back(std::thread(read_cache_job));
//
//            for (int i = 1; i <= n_threads; i++) { // counter begin from 1 !
//                threads.push_back(std::thread(fetch_job, i, uc, n_threads));
//            }
//
//            for (auto &t : threads) {
//                t.join();
//            }
//
//            decrypt_pool.join();
//
//            //merge(cache_db, tw, cache_string + result_string);
//            // return result;
//        }
//
//
//        void search(std::string kw, std::string tw, int uc, std::set <std::string> &ID) {
//            std::vector <std::string> op_ind;
//            std::string ind, op;
//            std::string l, e, value;
//            std::string cache_ind;
//            int counter = 0;
//            struct timeval t1, t2;
//            double search_time;
//            try {
//                gettimeofday(&t1, NULL);
//                std::string merge_string = get(cache_db, tw);
//                // Util::split(merge_string, '|', ID); // get all cached inds
//                gettimeofday(&t2, NULL);
//                //std::string merge_string = cache_ind;
//                if (kw != "") {
//                    {
//                        std::vector <std::thread> threads;
//                        for (int i = 1; i <= MAX_THREADS; i++) {
//                            threads.push_back(std::thread(search_task, kw, i, uc, MAX_THREADS, &ID));
//                        }
//                        // join theads
//                        for (auto &t : threads) {
//                            t.join();
//                        }
//                        gettimeofday(&t2, NULL);
//                        merge(ID, merge_string);
//                    }
//                    // merge to cache can be done by a seperate thread backgroud, the result can be returned before.
//                    // so we don't count the time...
//                }
//
//                //gettimeofday(&t2, NULL);
//
//                if (merge_string != "") {
//                    int s = merge(cache_db, tw, merge_string);
//                    assert(s == 0);
//                }
//                search_time = ((t2.tv_sec - t1.tv_sec) * 1000000.0 + t2.tv_usec - t1.tv_usec) / 1000.0;
//                search_log(kw, search_time, ID.size());
//            } catch (const std::exception &e) {
//                std::cerr << "in Search() " << e.what() << std::endl;
//                exit(1);
//            }
//        }


        std::string gen_enc_token(const std::string token) {
            // 用来生成 kw
            CryptoPP::byte k_s[17] = "0123456789abcdef";
            CryptoPP::byte iv_s[17] = "0123456789abcdef";

            // 使用padding方式将所有字符串补齐到16的整数倍长度
            std::string token_padding;
            std::string enc_token;
            try {
                CryptoPP::CFB_Mode<CryptoPP::AES>::Encryption e;
                e.SetKeyWithIV(k_s, AES128_KEY_LEN, iv_s, (size_t) CryptoPP::AES::BLOCKSIZE);
                token_padding = Util::padding(token);
                CryptoPP::byte cipher_text[token_padding.length()];
                e.ProcessData(cipher_text, (CryptoPP::byte *) token_padding.c_str(), token_padding.length());
                enc_token = std::string((const char *) cipher_text, token_padding.length());
            }
            catch (const CryptoPP::Exception &e) {
                std::cerr << "in gen_enc_token() " << e.what() << std::endl;
                exit(1);
            }
            return enc_token;
        }

// server RPC
        // search() 实现搜索操作
        Status search(ServerContext *context, const SearchRequestMessage *request, ServerWriter <SearchReply> *writer) {
            logger::log(logger::INFO) << "server: search(ServerContext *context, const SearchRequestMessage *request, ServerWriter <SearchReply> *writer)"<< std::endl;
            std::string kw = request->kw();
            std::string tw = request->tw();
            int uc = request->uc();
            struct timeval t1, t2;
            std::unordered_set <std::string> cache_ID, update_ID, result;
            std::string cache_string, update_string;
            gettimeofday(&t1, NULL);

            for (int i = uc; i >=1; i--) {
                std::string st_c_ = tw + std::to_string(i);
                //if (uc != 0) kw = gen_enc_token(w + "|" + std::to_string(uc));
                // 模拟P
                gen_enc_token(st_c_);

                std::string u = Util::H1(st_c_);
                std::string e;
                bool found = get(ss_db, u, e);
                if (found) {
                    std::string value = Util::Xor(e, Util::H2(st_c_));
                    std::string op, ind, pos;
                    parse(value, op, ind, pos);
                    //logger::log(logger::INFO) << "op= "+op+" ind= "+ Util::str2hex(ind)<< std::endl;
                    // 将位置信息也包含在结果中
                    std::string result_entry = Util::str2hex(ind) + "|" + Util::str2hex(pos);
                    result.insert(result_entry);
                } else {
                    logger::log(logger::ERROR) << "We were supposed to find something!" << std::endl;
                }
            }

            //search_parallel_simple(kw, tw, uc, 4, cache_ID, update_ID, cache_string, update_string);
            gettimeofday(&t2, NULL);
            double search_time = ((t2.tv_sec - t1.tv_sec) * 1000000.0 + t2.tv_usec - t1.tv_usec) / 1000.0;
            search_log(kw, search_time, uc);
            //merge(cache_db, tw, cache_string + update_string);
            SearchReply reply;
            //write->Write(cache_string + update_string);
//            for(int i = 0; i < result.size(); i++){
//            	reply.set_ind(result[i]);
//                writer->Write(reply);
//            }
            for (std::unordered_set<std::string>::iterator i = result.begin(); i != result.end(); i++) {
                reply.set_ind(*i);
                writer->Write(reply);
            }
            return Status::OK;
        }

        // update()实现单次更新操作
        Status update(ServerContext *context, const UpdateRequestMessage *request, ExecuteStatus *response) {
            std::string l = request->l();
            std::string e = request->e();
            int counter = request->counter();
            
            logger::log(logger::INFO) << "server update: counter=" << counter << std::endl;
            
            int status = 0;
            if (counter == 2) {
                // counter=2: 删除操作（删除旧模糊索引）
                logger::log(logger::INFO) << "Deleting old fuzzy index at: " << Util::str2hex(l.substr(0, 8)) << std::endl;
                status = delete_entry(ss_db, l);
                // 删除失败不影响整体流程（可能索引不存在）
                if (status != 0) {
                    logger::log(logger::INFO) << "Delete failed (entry may not exist), continuing..." << std::endl;
                }
            } else {
                // counter=0/1: 存储操作（精确索引或模糊链接）
                status = store(ss_db, l, e);
                assert(status == 0);
                if (status != 0) {
                    response->set_status(false);
                    return Status::CANCELLED;
                }
            }
            
            response->set_status(true);
            return Status::OK;
        }

        // batch_update()实现批量更新操作
        Status batch_update(ServerContext *context, ServerReader<UpdateRequestMessage> *reader, ExecuteStatus *response) {
            logger::log(logger::INFO) << "server batch_update()"<< std::endl;
            UpdateRequestMessage request;
            int update_count = 0;
            int delete_count = 0;
            
            while (reader->Read(&request)) {
                std::string l = request.l();
                std::string e = request.e();
                int counter = request.counter();
                
                if (counter == 2) {
                    // counter=2: 删除操作（删除旧模糊索引）
                    delete_entry(ss_db, l);
                    delete_count++;
                } else {
                    // counter=0/1: 存储操作（精确索引或模糊链接）
                    store(ss_db, l, e);
                    update_count++;
                }
            }
            
            logger::log(logger::INFO) << "Batch update completed: " << update_count 
                << " updates, " << delete_count << " deletes" << std::endl;
            response->set_status(true);
            return Status::OK;
        }

        // batch_cache(), only used for expriment simulation
        Status batch_cache(ServerContext *context, ServerReader <CacheRequestMessage> *reader, ExecuteStatus *response) {
            std::string tw;
            std::string inds;

            CacheRequestMessage request;
            while (reader->Read(&request)) {
                tw = request.tw();
                inds = request.inds();
                int s = merge(cache_db, tw, inds);
                assert(s == 0);
            }

            response->set_status(true);
            return Status::OK;
        }
        
        // 短语搜索处理
        Status phrase_search(ServerContext *context, const PhraseSearchRequest *request, ServerWriter<PhraseSearchReply> *writer) {
            logger::log(logger::INFO) << "server: phrase_search with " << request->tokens_size() << " keywords" << std::endl;
            
            if (request->tokens_size() < 2) {
                logger::log(logger::ERROR) << "Phrase search requires at least 2 keywords" << std::endl;
                return Status::CANCELLED;
            }
            
            try {
                if (request->c().empty() || request->psi().empty()) {
                    logger::log(logger::ERROR) << "Phrase search missing location trapdoor fields" << std::endl;
                    return Status::CANCELLED;
                }
                // 创建P3位置加密实例
                P3PositionEncryption pos_enc;
                pos_enc.initialize(CryptoPP::Integer::Zero(), CryptoPP::Integer::Zero());
                
                // 设置分散因子
                pos_enc.set_dispersal_factor(request->psi());
                std::string enc_one = request->c();
                
                // 第一步：为每个关键词收集文档和位置信息
                std::vector<std::map<std::string, std::vector<std::string>>> keyword_docs_positions;
                
                for (int i = 0; i < request->tokens_size(); i++) {
                    const PhraseKeywordToken& token = request->tokens(i);
                    std::string kw = token.kw();
                    std::string tw = token.tw();
                    int uc = token.uc();
                    
                    std::map<std::string, std::vector<std::string>> doc_positions;
                    
                    // 搜索该关键词的所有文档和位置
                    for (int j = 1; j <= uc; j++) {
                        std::string st_c_ = tw + std::to_string(j);
                        std::string u = Util::H1(st_c_);
                        std::string e;
                        bool found = get(ss_db, u, e);
                        
                        if (found) {
                            std::string value = Util::Xor(e, Util::H2(st_c_));
                            std::string op, ind, encrypted_pos;
                            parse_p3(value, op, ind, encrypted_pos);
                            
                            if (op == "1") {
                                doc_positions[ind].push_back(encrypted_pos);
                            }
                        }
                    }
                    
                    keyword_docs_positions.push_back(doc_positions);
                }
                
                // 第二步：找到包含所有关键词的文档
                std::set<std::string> common_docs;
                if (!keyword_docs_positions.empty()) {
                    // 从第一个关键词的文档开始
                    for (const auto& doc_pos : keyword_docs_positions[0]) {
                        common_docs.insert(doc_pos.first);
                    }
                    
                    // 与其他关键词求交集
                    for (size_t i = 1; i < keyword_docs_positions.size(); i++) {
                        std::set<std::string> current_docs;
                        for (const auto& doc_pos : keyword_docs_positions[i]) {
                            current_docs.insert(doc_pos.first);
                        }
                        
                        std::set<std::string> intersection;
                        std::set_intersection(common_docs.begin(), common_docs.end(),
                                            current_docs.begin(), current_docs.end(),
                                            std::inserter(intersection, intersection.begin()));
                        common_docs = intersection;
                    }
                }
                
                // 第三步：对每个共同文档，检查位置是否连续
                std::set<std::string> phrase_docs;
                for (const std::string& doc_id : common_docs) {
                    if (check_consecutive_positions_in_doc(doc_id, keyword_docs_positions, pos_enc, enc_one)) {
                        phrase_docs.insert(doc_id);
                    }
                }
                
                // 第四步：返回包含精确短语的文档
                PhraseSearchReply reply;
                for (const std::string& doc_id : phrase_docs) {
                    reply.set_ind(doc_id);
                    writer->Write(reply);
                }
                
                logger::log(logger::INFO) << "Phrase search completed: " << phrase_docs.size() << " phrase matches found" << std::endl;
                return Status::OK;
                
            } catch (const std::exception& e) {
                std::cerr << "Error in phrase_search: " << e.what() << std::endl;
                return Status::CANCELLED;
            }
        }
        
    private:
        /**
         * 检查文档中关键词位置是否连续
         */
        bool check_consecutive_positions_in_doc(const std::string& doc_id, 
                                               const std::vector<std::map<std::string, std::vector<std::string>>>& keyword_docs_positions,
                                               P3PositionEncryption& pos_enc,
                                               const std::string& enc_one) {
            // 收集该文档中每个关键词的所有位置
            std::vector<std::vector<std::string>> doc_keyword_positions;
            
            for (const auto& keyword_docs : keyword_docs_positions) {
                auto it = keyword_docs.find(doc_id);
                if (it != keyword_docs.end()) {
                    doc_keyword_positions.push_back(it->second);
                } else {
                    return false;  // 该文档不包含某个关键词
                }
            }
            
            // 检查是否存在连续的位置序列
            // 简化实现：检查第一个关键词的每个位置，看是否能找到后续关键词的相邻位置
            logger::log(logger::INFO) << "    Document has " << doc_keyword_positions.size() << " keywords" << std::endl;
            logger::log(logger::INFO) << "    First keyword has " << doc_keyword_positions[0].size() << " positions" << std::endl;
            
            for (const std::string& pos1 : doc_keyword_positions[0]) {
                bool found_consecutive_sequence = true;
                std::string current_pos = pos1;
                
                logger::log(logger::INFO) << "    Testing sequence starting from position (len=" << pos1.length() << ")" << std::endl;
                
                for (size_t i = 1; i < doc_keyword_positions.size(); i++) {
                    bool found_next = false;
                    
                    logger::log(logger::INFO) << "      Keyword " << (i+1) << " has " << doc_keyword_positions[i].size() << " positions" << std::endl;
                    
                    for (const std::string& next_pos : doc_keyword_positions[i]) {
                        // 检查current_pos和next_pos是否相邻
                        bool is_consecutive = pos_enc.verify_consecutive_positions(current_pos, next_pos, enc_one);
                        logger::log(logger::INFO) << "        Verify consecutive: " << (is_consecutive ? "YES" : "NO") << std::endl;
                        
                        if (is_consecutive) {
                            current_pos = next_pos;
                            found_next = true;
                            break;
                        }
                    }
                    
                    if (!found_next) {
                        found_consecutive_sequence = false;
                        logger::log(logger::INFO) << "      No consecutive position found for keyword " << (i+1) << std::endl;
                        break;
                    }
                }
                
                if (found_consecutive_sequence) {
                    logger::log(logger::INFO) << "    Found consecutive sequence!" << std::endl;
                    return true;  // 找到连续序列
                }
            }
            
            logger::log(logger::INFO) << "    No consecutive sequence found" << std::endl;
            return false;  // 没有找到连续序列
        }
        
        /**
         * Algorithm 3 - 模糊短语搜索（Fuzzy Phrase Search）
         * 实现论文中的单关键词搜索作为短语搜索的基础
         */
        Status fuzzy_phrase_search(ServerContext *context, const FuzzyPhraseSearchRequest *request, 
                                   ServerWriter<PhraseSearchReply> *writer) {
            logger::log(logger::INFO) << "server: fuzzy_phrase_search with " << request->keywords_size() << " keywords" << std::endl;
            
            if (request->keywords_size() == 0) {
                logger::log(logger::ERROR) << "Empty fuzzy phrase search request" << std::endl;
                return Status::CANCELLED;
            }
            
            try {
                // 定义空状态（⊥）的约定值：16字节的零（与客户端一致）
                const std::string EMPTY_STATE(16, '\0');
                
                // 对每个关键词执行单关键词模糊搜索，得到结果集 Y_j
                std::vector<std::map<std::string, std::vector<std::string>>> all_keyword_results;
                
                for (int kw_idx = 0; kw_idx < request->keywords_size(); kw_idx++) {
                    const FuzzyKeywordRequest& keyword_req = request->keywords(kw_idx);
                    size_t L = keyword_req.layers_size();
                    
                    logger::log(logger::INFO) << "Processing keyword " << (kw_idx+1) 
                        << " with " << L << " state layers" << std::endl;
                    
                    // Y[ind] = {encloc} 存储该关键词的搜索结果
                    std::map<std::string, std::vector<std::string>> Y;
                    
                    // 收集所有操作记录（包括添加和删除）
                    std::vector<std::tuple<std::string, std::string, std::string>> operations; // (op, ind, encloc)
                    
                    // 遍历每个状态层 i (从 1 到 L)
                    for (size_t i = 0; i < L; i++) {
                        const TrapDoorLayer& layer = keyword_req.layers(i);
                        std::string HS_i = layer.hs();
                        std::string TW_i = layer.tw();
                        size_t num_trapdoors = layer.trapdoors_size();
                        
                        logger::log(logger::INFO) << "  Layer " << (i+1) << ": " 
                            << num_trapdoors << " trapdoors" << std::endl;
                        
                        bool found = false;
                        std::string e_i;  // 当前层找到的索引值
                        
                        // 对每个模糊变体陷门 U[i][j]
                        for (size_t j = 0; j < num_trapdoors; j++) {
                            std::string u_ij = layer.trapdoors(j);
                            std::string value;
                            
                            // 查找 T[U[i][j]]
                            if (get(ss_db, u_ij, value)) {
                                logger::log(logger::INFO) << "    Trapdoor " << j 
                                    << " hit! value.length()=" << value.length() << std::endl;
                                
                                // 判断是 trapdoor 还是真实数据
                                // 通过长度区分：trapdoor 是32字节（H1输出），真实数据更长
                                if (value.length() == 32) {
                                    // 是 trapdoor，跳转到精确关键词地址
                                    std::string exact_u = value;
                                    logger::log(logger::INFO) << "    This is a fuzzy link, exact_u(hex)=" 
                                        << Util::str2hex(exact_u) << std::endl;
                                    
                                    if (get(ss_db, exact_u, e_i)) {
                                        if (e_i.empty()) {
                                            logger::log(logger::ERROR) << "    Found key but value is EMPTY!" << std::endl;
                                            continue;  // 跳过这个trapdoor，继续查找
                                        }
                                        logger::log(logger::INFO) << "    Found exact entry! e_i.length()=" 
                                            << e_i.length() << std::endl;
                                        found = true;
                                        break;
                                    } else {
                                        logger::log(logger::ERROR) << "    Exact entry NOT found in database!" << std::endl;
                                    }
                                } else {
                                    // 是真实数据
                                    e_i = value;
                                    found = true;
                                    logger::log(logger::INFO) << "    Found exact match at trapdoor " 
                                        << j << std::endl;
                                    break;
                                }
                            }
                        }
                        
                        if (!found) {
                            logger::log(logger::INFO) << "  Layer " << (i+1) << ": No match found, skipping" << std::endl;
                            continue;
                        }
                        
                        // 解密第一条记录
                        std::string payload = Util::Xor(e_i, HS_i);
                        
                        logger::log(logger::INFO) << "  HS_i(used for decrypt)=" << Util::str2hex(HS_i) << std::endl;
                        logger::log(logger::INFO) << "  Decrypted payload length: " << payload.length() << std::endl;
                        
                        // 提取字段：(st_{c-1}, op, encloc, ind)
                        // 注意：状态长度是16字节（128位），不是32字节
                        std::string st_c_minus_1 = payload.substr(0, 16);  // 前16字节是状态
                        std::string op = payload.substr(16, 1);             // 1字节操作
                        std::string encloc = payload.substr(17, payload.length() - 17 - 100);  // 位置加密
                        std::string ind = payload.substr(payload.length() - 100);  // 最后100字节是文档ID
                        
                        // 清理ind：去除填充字符，只保留有效的文档ID
                        size_t null_pos = ind.find('\0');
                        if (null_pos != std::string::npos) {
                            ind = ind.substr(0, null_pos);
                        }
                        
                        logger::log(logger::INFO) << "  Extracted: op='" << op << "', ind='" << ind << "'" << std::endl;
                        logger::log(logger::INFO) << "  st_c_minus_1=" << Util::str2hex(st_c_minus_1.substr(0, 8)) << std::endl;
                        
                        // 收集操作记录（稍后统一处理）
                        operations.push_back(std::make_tuple(op, ind, encloc));
                        logger::log(logger::INFO) << "  Collected operation: op='" << op << "', ind='" << ind 
                            << "', encloc.length()=" << encloc.length() << std::endl;
                        
                        // 链回溯：while st_c ≠ ⊥
                        std::string st_c = st_c_minus_1;
                        int chain_depth = 0;
                        
                        logger::log(logger::INFO) << "  Starting chain backtracking from st_c=" 
                            << Util::str2hex(st_c.length() > 8 ? st_c.substr(0, 8) : st_c) << std::endl;
                        
                        while (st_c != EMPTY_STATE && !st_c.empty()) {
                            chain_depth++;
                            logger::log(logger::INFO) << "  Chain depth " << chain_depth 
                                << ": st_c=" << Util::str2hex(st_c.length() > 8 ? st_c.substr(0, 8) : st_c) << std::endl;
                            
                            // 计算 u_c = H1(TW[i] || st_c)
                            std::string u_c = Util::H1(TW_i + st_c);
                            std::string e_c;
                            
                            logger::log(logger::INFO) << "    u_c(hex)=" << Util::str2hex(u_c) << std::endl;
                            
                            if (!get(ss_db, u_c, e_c)) {
                                logger::log(logger::INFO) << "    No entry found, ending backtracking" << std::endl;
                                break;  // 没有找到历史记录，结束回溯
                            }
                            
                            logger::log(logger::INFO) << "    Found entry, e_c.length()=" << e_c.length() << std::endl;
                            
                            // 解密：(st_{c-1}, op, encloc, ind) ← (e_c ⊕ H2(st_c))
                            std::string h2_st_c = Util::H2(st_c);
                            payload = Util::Xor(e_c, h2_st_c);
                            
                            // 检查payload长度
                            if (payload.length() < 117) {  // op(1) + encloc(至少16) + ind(100)
                                logger::log(logger::INFO) << "    Invalid payload length: " << payload.length() << std::endl;
                                break;
                            }
                            
                            // 统一处理：所有payload都有16字节的st_c_minus_1（第一次更新时为16字节的0）
                            st_c_minus_1 = payload.substr(0, 16);  // 前16字节是状态
                            op = payload.substr(16, 1);
                            encloc = payload.substr(17, payload.length() - 17 - 100);
                            ind = payload.substr(payload.length() - 100);
                            
                            // 检查st_c_minus_1是否为16字节的0（表示第一次更新）
                            bool is_first_update = (st_c_minus_1 == std::string(16, '\0'));
                            if (is_first_update) {
                                logger::log(logger::INFO) << "    First update detected (st_c_minus_1 is all zeros)" << std::endl;
                                st_c_minus_1 = "";  // 设置为空，终止链回溯
                            }
                            
                            // 清理ind：去除填充字符
                            size_t null_pos = ind.find('\0');
                            if (null_pos != std::string::npos) {
                                ind = ind.substr(0, null_pos);
                            }
                            
                            logger::log(logger::INFO) << "    Decrypted: op='" << op << "', ind='" << ind << "'" << std::endl;
                            
                            // 收集操作记录
                            operations.push_back(std::make_tuple(op, ind, encloc));
                            logger::log(logger::INFO) << "    Collected operation: op='" << op << "', ind='" << ind << "'" << std::endl;
                            
                            // 移动到前一个状态
                            st_c = st_c_minus_1;
                        }
                    }
                    
                    // 处理收集到的所有操作：先添加后删除
                    logger::log(logger::INFO) << "Processing " << operations.size() << " collected operations" << std::endl;
                    for (const auto& op_tuple : operations) {
                        std::string op = std::get<0>(op_tuple);
                        std::string ind = std::get<1>(op_tuple);
                        std::string encloc = std::get<2>(op_tuple);
                        
                        if (op == "1") {  // add
                            Y[ind].push_back(encloc);
                            logger::log(logger::INFO) << "  Process ADD: " << ind << std::endl;
                        }
                    }
                    
                    // 处理删除操作
                    for (const auto& op_tuple : operations) {
                        std::string op = std::get<0>(op_tuple);
                        std::string ind = std::get<1>(op_tuple);
                        std::string encloc = std::get<2>(op_tuple);
                        
                        if (op == "0") {  // del
                            auto it = Y.find(ind);
                            if (it != Y.end()) {
                                auto& locs = it->second;
                                size_t before_size = locs.size();
                                locs.erase(std::remove(locs.begin(), locs.end(), encloc), locs.end());
                                size_t after_size = locs.size();
                                logger::log(logger::INFO) << "  Process DELETE from " << ind 
                                    << ": removed " << (before_size - after_size) << " entries" << std::endl;
                                // 如果文档的所有位置都被删除了，移除该文档
                                if (locs.empty()) {
                                    Y.erase(it);
                                    logger::log(logger::INFO) << "  Document " << ind << " completely removed" << std::endl;
                                }
                            }
                        }
                    }
                    
                    all_keyword_results.push_back(Y);
                    logger::log(logger::INFO) << "Keyword " << (kw_idx+1) << " found in " 
                        << Y.size() << " documents" << std::endl;
                }
                
                // 如果是单关键词搜索，直接返回结果
                if (request->keywords_size() == 1) {
                    for (const auto& entry : all_keyword_results[0]) {
                        PhraseSearchReply reply;
                        reply.set_ind(entry.first);
                        writer->Write(reply);
                    }
                    logger::log(logger::INFO) << "Single keyword search returned " 
                        << all_keyword_results[0].size() << " documents" << std::endl;
                    return Status::OK;
                }
                
                // ========== Algorithm 4: 多关键词短语搜索 ==========
                
                // Step 4: 计算交集 IDcand = ∩(j=1 to m) IDs(Yj)
                std::set<std::string> common_docs;
                
                // 从第一个关键词的文档集开始
                for (const auto& entry : all_keyword_results[0]) {
                    common_docs.insert(entry.first);
                }
                
                logger::log(logger::INFO) << "First keyword has " << common_docs.size() << " documents" << std::endl;
                
                // 与其他关键词求交集
                for (size_t i = 1; i < all_keyword_results.size(); i++) {
                    std::set<std::string> current_docs;
                    for (const auto& entry : all_keyword_results[i]) {
                        current_docs.insert(entry.first);
                    }
                    
                    logger::log(logger::INFO) << "Keyword " << (i+1) << " has " << current_docs.size() << " documents" << std::endl;
                    
                    std::set<std::string> intersection;
                    std::set_intersection(common_docs.begin(), common_docs.end(),
                                        current_docs.begin(), current_docs.end(),
                                        std::inserter(intersection, intersection.begin()));
                    common_docs = intersection;
                }
                
                logger::log(logger::INFO) << "Common documents (IDcand): " << common_docs.size() << std::endl;
                
                if (common_docs.empty()) {
                    logger::log(logger::INFO) << "No common documents found for all keywords" << std::endl;
                    return Status::OK;
                }
                
                // Step 5-6: 初始化P3位置加密和短语结果集
                P3PositionEncryption pos_enc;
                pos_enc.initialize(CryptoPP::Integer::Zero(), CryptoPP::Integer::Zero());
                
                // 检查是否提供了位置验证参数
                bool has_position_params = !request->psi().empty() && !request->c().empty();
                
                if (has_position_params) {
                    pos_enc.set_dispersal_factor(request->psi());
                    std::string enc_one = request->c();
                    
                    logger::log(logger::INFO) << "Position verification enabled" << std::endl;
                    
                    // Step 7-20: 对每个候选文档验证位置连续性
                    std::set<std::string> phrase_docs;
                    
                    for (const std::string& doc_id : common_docs) {
                        logger::log(logger::INFO) << "  Checking positions for document: " << doc_id << std::endl;
                        
                        // Step 8: 验证该文档中关键词位置是否连续
                        if (check_consecutive_positions_in_doc(doc_id, all_keyword_results, pos_enc, enc_one)) {
                            phrase_docs.insert(doc_id);
                            logger::log(logger::INFO) << "    ✓ Consecutive positions verified" << std::endl;
                        } else {
                            logger::log(logger::INFO) << "    ✗ Positions not consecutive" << std::endl;
                        }
                    }
                    
                    // Step 21: 返回包含精确短语的文档
                    for (const std::string& doc_id : phrase_docs) {
                        PhraseSearchReply reply;
                        reply.set_ind(doc_id);
                        writer->Write(reply);
                    }
                    
                    logger::log(logger::INFO) << "Fuzzy phrase search completed: " 
                        << phrase_docs.size() << " phrase matches found" << std::endl;
                    
                } else {
                    // 如果没有提供位置参数，只返回包含所有关键词的文档（不验证连续性）
                    logger::log(logger::INFO) << "Position verification disabled (no psi/c provided)" << std::endl;
                    
                    for (const std::string& doc_id : common_docs) {
                        PhraseSearchReply reply;
                        reply.set_ind(doc_id);
                        writer->Write(reply);
                    }
                    
                    logger::log(logger::INFO) << "Fuzzy phrase search completed: " 
                        << common_docs.size() << " documents with all keywords found" << std::endl;
                }
                
                return Status::OK;
                
            } catch (const std::exception& e) {
                logger::log(logger::ERROR) << "Error in fuzzy_phrase_search: " << e.what() << std::endl;
                return Status::CANCELLED;
            }
        }
        
        /**
         * 手动触发数据库完全压缩
         * 用于实验前统一数据库状态，消除LSM树压缩调度的随机性
         */
        Status compact_db(ServerContext* context, const google::protobuf::Empty* request, 
                         ExecuteStatus* response) override {
            try {
                logger::log(logger::INFO) << "Manual compaction triggered" << std::endl;
                
                auto start = std::chrono::high_resolution_clock::now();
                
                // 压缩整个数据库：从最小键到最大键
                rocksdb::CompactRangeOptions compact_options;
                compact_options.change_level = true;         // 允许改变层级
                compact_options.target_level = -1;           // 压缩到最底层
                compact_options.bottommost_level_compaction = 
                    rocksdb::BottommostLevelCompaction::kForce;  // 强制压缩最底层
                
                rocksdb::Status s = ss_db->CompactRange(compact_options, nullptr, nullptr);
                
                auto end = std::chrono::high_resolution_clock::now();
                auto duration = std::chrono::duration_cast<std::chrono::milliseconds>(end - start).count();
                
                if (s.ok()) {
                    logger::log(logger::INFO) << "Manual compaction completed in " 
                        << duration << " ms" << std::endl;
                    response->set_status(true);
                    return Status::OK;
                } else {
                    logger::log(logger::ERROR) << "Manual compaction failed: " 
                        << s.ToString() << std::endl;
                    response->set_status(false);
                    return Status::CANCELLED;
                }
                
            } catch (const std::exception& e) {
                logger::log(logger::ERROR) << "Error in compact_db: " << e.what() << std::endl;
                response->set_status(false);
                return Status::CANCELLED;
            }
        }
    };

}// namespace DistSSE

// static member must declare out of main function !!!
rocksdb::DB *DistSSE::DistSSEServiceImpl::ss_db;
// rocksdb::DB* DistSSE::DistSSEServiceImpl::ss_db_read;
rocksdb::DB *DistSSE::DistSSEServiceImpl::cache_db;

std::mutex DistSSE::DistSSEServiceImpl::result_mtx;
//std::mutex DistSSE::DistSSEServiceImpl::cache_write_mtx;

void RunServer(std::string db_path, std::string cache_path, int concurrent, std::string logFilePath) {
    DistSSE::logger::set_benchmark_file(logFilePath);
    std::string server_address("0.0.0.0:50051");
    DistSSE::DistSSEServiceImpl service(db_path, cache_path, concurrent);
    ServerBuilder builder;
    
    // 设置更大的消息限制（1536MB = 1.5GB）
    builder.SetMaxReceiveMessageSize(1536 * 1024 * 1024);
    builder.SetMaxSendMessageSize(1536 * 1024 * 1024);
    
    builder.AddListeningPort(server_address, grpc::InsecureServerCredentials());
    builder.RegisterService(&service);
    std::unique_ptr <Server> server(builder.BuildAndStart());
    DistSSE::logger::log(DistSSE::logger::INFO) << "Server listening on " << server_address << std::endl;
    server->Wait();
}

#endif // DISTSSE_SERVER_H

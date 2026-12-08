#include "afl-fuzz.h"

#include <jsoncpp/json/json.h>
#include <fstream>
#include <algorithm>
#include <sys/time.h>
#include <map>
#include <iostream>
#include <vector>
#include <string>
#include <unordered_map>

#include <sys/wait.h>
#include <sys/prctl.h>
#include <signal.h>


#ifdef __cplusplus
extern "C" {
#endif 

std::map<u32, std::map<u32, u32>> func_dist_map;
u8 unvisited_func_map[FUNC_SIZE];

std::vector<u32> seed_length;


static std::string get_tmp_dir() {
  const char *env = std::getenv("TMP_DIR");
  if (!env || !*env) {
    fprintf(stderr, "[Bayzzer] ERROR: TMP_DIR environment variable is not set.\n");
    exit(1);
  }
  return std::string(env);
}

/* initialize loading static maps */

void initialized_bug_map() {

  std::string temporary_dir = get_tmp_dir();
  std::map<std::string, u32> func2id;
  std::ifstream fi(temporary_dir + "/funcid.csv");
  if (fi.is_open()) {
    std::string line;
    while (getline(fi, line)) {
      
      std::size_t dis_pos = line.find(",");
      std::string fname = line.substr(dis_pos + 1, line.length() - dis_pos);
      std::string idx_str = line.substr(0, dis_pos);
      func2id.emplace(fname, atoi(idx_str.c_str()));
      // std::cout << fname << " : " << idx_str << "\n";
    }
  }

  /* initialized vuln functions */
  std::ifstream bfunc(temporary_dir + "/vulnfunc.csv", std::ifstream::binary);
  if (bfunc.is_open()) {
    std::string line;
    while (getline(bfunc, line)) {
      auto biter = func2id.find(line);
      if (biter != func2id.end()) {
        if (biter->second < FUNC_SIZE) unvisited_func_map[biter->second] = 1;
      }
      // else PFATAL("Failed found func %s.", line.c_str());
    }
  }
  
}

void initialized_dist_map() {

  Json::Value shortest_dist_map;
  Json::Reader reader;
  std::string temporary_dir = get_tmp_dir(), errs;
  std::ifstream dist_map(temporary_dir + "/runtimes/calldst.json", std::ifstream::binary);
  
  if (!reader.parse(dist_map, shortest_dist_map, false))
    PFATAL("Failed loading dist map !");

  for (auto dst_s : shortest_dist_map.getMemberNames()) {

    std::map<u32, u32> func_shortest;
    Json::Value func_shortest_value = shortest_dist_map[dst_s];
    
    for (auto src_s : func_shortest_value.getMemberNames()) {
  
      func_shortest.insert(std::make_pair(std::stoi(src_s), func_shortest_value[src_s].asInt()));
  
    }
    
    func_dist_map.insert(std::make_pair(std::stoi(dst_s), func_shortest));
  
  }

  initialized_bug_map();

}


void write_function_log(afl_state_t *afl, struct queue_entry *q1, struct queue_entry *q2,
                        u32 dist1, u32 dist2, u32 func_id) {
  
  if (!afl->function_debug_log) {
    
    afl->function_debug_log = (u8*)malloc(strlen((const char *)afl->out_dir) + 17);//alloc_printf("%s/func_debug.log", afl->out_dir);
    sprintf((char *)afl->function_debug_log, "%s/func_debug.log", afl->out_dir);
    afl->function_debug_fd = fopen((char *)afl->function_debug_log, "w");

  }

  if (q2) {

    // u64 current_ms = get_cur_time_us() / 1000 - afl->start_time;

    fprintf(afl->function_debug_fd, "for function %d, update to s%d, distance %d.\n",
            // current_ms / 1000 / 3600, (current_ms / 1000 / 60) % 60, (current_ms / 1000) % 60,
            func_id, q2->id, dist2);
    // std::cout << "for function " <<  func_id << ", update to s" << q2->id << ", distance " << dist2 << ".\n";
  
  }
  

}

/* wrapper to update top_rated_explore */
void update_bitmap_score_explore(afl_state_t *afl) {

  if (!afl->virgin_funcs) return ;

  if (!afl->shortest_dist) {
    
    afl->shortest_dist = (u32 *)ck_alloc(sizeof(u32) * FUNC_SIZE);

    for (u32 i = 0; i < FUNC_SIZE; i ++) afl->shortest_dist[i] = UNREACHABLE_DIST;
  
  }

  for (u32 i = 0; i < FUNC_SIZE; i ++) {
    // there are unvisited label in this function and it's not touched yet
    if (!unvisited_func_map[i] || afl->virgin_funcs[i]) continue;

    if (afl->top_rated_explore[i]) {
      // if (top_rated_explore[i]->favored) 
      //   top_rated_explore[i]->favored = 0;
      if (afl->top_rated_explore[i]->fuzz_level) 
        afl->top_rated_explore[i] = NULL;
    }
    // iterate over queue to find a seed with shortest distance
    for (u32 sid = 0; sid < afl->queued_items; sid ++) {
      struct queue_entry *q = afl->queue_buf[sid];
      // skip fuzzed seed or initial seed when its' trace_func not updated
      if (q->fuzz_level || !q->trace_func) continue;
      u32 fexp_score = 0, shortest_dist = UNREACHABLE_DIST;
      u64 fav_factor = q->len * q->exec_us;
      // iterate over shortest map 
      for (auto iter = func_dist_map[i].begin(); iter != func_dist_map[i].end(); iter ++) {
        if (q->trace_func[iter->first])
          if (iter->second < shortest_dist)
            shortest_dist = iter->second;
      }

      if (shortest_dist != UNREACHABLE_DIST) fexp_score = shortest_dist * 100;

      if (fexp_score) {
        if (!afl->top_rated_explore[i]) {
          write_function_log(afl, afl->top_rated_explore[i], q, afl->shortest_dist[i], fexp_score / 100, i);
          afl->top_rated_explore[i] = q;
          afl->shortest_dist[i] = fexp_score;
        }
        else {
          if (fexp_score < afl->shortest_dist[i]) {
            write_function_log(afl, afl->top_rated_explore[i], q, afl->shortest_dist[i], fexp_score / 100, i);
            afl->top_rated_explore[i] = q;
            afl->shortest_dist[i] = fexp_score;
          }
          if (fexp_score == afl->shortest_dist[i] && 
              fav_factor < afl->top_rated_explore[i]->exec_us * afl->top_rated_explore[i]->len) {
            write_function_log(afl, afl->top_rated_explore[i], q, afl->shortest_dist[i], fexp_score / 100, i);
            afl->top_rated_explore[i] = q;
            afl->shortest_dist[i] = fexp_score;
          }
        }
      }

    }
  }

}


/* wrapper to update exploit threshould */
void target_ranking(afl_state_t *afl) {

  std::vector<std::uint32_t> reached_bugs;
  std::uint32_t max_value = 1;

  if (!afl->reach_bits_count || !afl->trigger_bits_count) return ;

  int reach_count = 0;

  for (u32 i = 0; i < VMAP_COUNT; i ++) {

    if (afl->reach_bits_count[i] && !afl->trigger_bits_count[i]) reach_count++;
    
    if(!afl->is_top_ranked[i]) continue;
    if (afl->reach_bits_count[i] && !afl->trigger_bits_count[i]) {
      
      reached_bugs.push_back(afl->reach_bits_count[i]);
      
      if (max_value < afl->reach_bits_count[i]) max_value = afl->reach_bits_count[i];
    
    }
  
  }

  std::sort(reached_bugs.begin(), reached_bugs.end());
  if(reached_bugs.size() <= 10 || reached_bugs.size() < reach_count * 0.1){
    if(!reached_bugs.empty()) afl->exploit_threshould = reached_bugs.back();
    return;
  }
  if (max_value != 1) {

    float rate = afl->pending_not_fuzzed / afl->queued_items;
    
    if (rate < 0.2) rate = 0.2;
    
    else if (rate < 0.5) rate = 0.15;
    
    else rate = 0.1;
    
    afl->exploit_threshould = reached_bugs[reached_bugs.size() * rate];
  
  }


}

FILE* libdai_in;
FILE* libdai_out;
int query_l, query_r, target_count;
u32 *last_evidence, *rank;

void init_libdai(){
  const char *tmp_dir_env = std::getenv("TMP_DIR");
  if (!tmp_dir_env || !*tmp_dir_env) {
    fprintf(stderr, "[Bayzzer] ERROR: TMP_DIR environment variable is not set.\n");
    exit(1);
  }
  int inpipefd[2];
  int outpipefd[2];
  pipe(inpipefd);
  pipe(outpipefd);
  pid_t pid = fork();
  if(pid == 0){
    dup2(outpipefd[0], STDIN_FILENO);
    dup2(inpipefd[1], STDOUT_FILENO);
    // fclose(stderr);
    prctl(PR_SET_PDEATHSIG, SIGTERM);
    std::string fg_path = std::string(tmp_dir_env) + "/factor-graph.causal_fg";
    const char *bingo_bin = std::getenv("BAYZZER_BINGO_WRAPPER");
    if (bingo_bin && *bingo_bin) {
      execlp(bingo_bin, bingo_bin, fg_path.c_str(), NULL);
    }
    execlp("bingo_wrapper", "bingo_wrapper", fg_path.c_str(), NULL);
    execlp("/libdai/bin/bingo_wrapper", "/libdai/bin/bingo_wrapper", fg_path.c_str(), NULL);
    fprintf(stderr, "[Bayzzer] ERROR: failed to execute bingo_wrapper (set BAYZZER_BINGO_WRAPPER or add bingo_wrapper to PATH).\n");
    exit(1);
  }
  close(outpipefd[0]);
  close(inpipefd[1]);
  libdai_in = fdopen(outpipefd[1], "w");
  libdai_out = fdopen(inpipefd[0], "r");
  FILE *identifer = fopen((std::string(tmp_dir_env) + "/identifer.out").c_str(), "r");
  if (!identifer) {
    fprintf(stderr, "[Bayzzer] ERROR: failed to open %s/identifer.out.\n", tmp_dir_env);
    exit(1);
  }
  fscanf(identifer, "%d%d", &query_r, &query_l), query_r--;
  fclose(identifer);
  target_count = query_r - query_l;
}

void runBP(afl_state_t *afl){
  fprintf(libdai_in, "UC\n");
  for(int i = 0;i < target_count;i++) if(last_evidence[i]) fprintf(libdai_in, "O %d %s\n", query_l + i, last_evidence[i] == 1 ? "true" : "false");
  fprintf(libdai_in, "BP 1e-6 500 1000 100\n");
  fprintf(libdai_in, "Q %d %d\n", query_l, query_r);
  fflush(libdai_in);
  int cnt;
  fscanf(libdai_out, "%d", &cnt);
  static int query_tot = 0;
  char fn[256];
  snprintf(fn, sizeof(fn), "%s/rank%d.out", afl->out_dir, ++query_tot);
  FILE *rank_out = fopen(fn, "w");
  for(int i = 1;i <= cnt;i++){
    int x;
    double y;
    fscanf(libdai_out, "%d%lf", &x, &y);
    // if(!afl->reach_bits_count[i]) continue;
    fprintf(rank_out, "%d %.20f\n", x, y);
    rank[x - query_l] = i;
  }
  fclose(rank_out);
}

void update_rank(afl_state_t *afl){
  bool same = true;
  if (unlikely(!last_evidence)) {
    last_evidence = (u32*) ck_alloc(sizeof(u32) * VMAP_COUNT);
    rank = (u32*) ck_alloc(sizeof(u32) * VMAP_COUNT);
    init_libdai();
    for(int i = 0;i < target_count;i++) last_evidence[i] = 0;
    same = false;
  }
  int reach_count = 0;
  std::vector<int> w;
  for(int i = 0;i < target_count;i++){
    if(afl->reach_bits_count[i]) reach_count++;
    if(afl->is_top_ranked[i]) w.push_back(afl->reach_bits_count_top_ranked[i]);
  }
  char fn[256];
  snprintf(fn, sizeof(fn), "%s/reach.out", afl->out_dir);
  FILE *file = fopen(fn, "a");
  fprintf(file, "BP %lld: ", afl->bp_start_time - afl->start_time);
  if(!w.empty()){
    std::sort(w.begin(), w.end(), std::greater<int>());
    // int limit = w[std::min(int(reach_count * NEGATIVE_TOP_RANKED_RATIO + 0.5), (int)w.size() - 1)];
    for(int i = 0;i < target_count;i++){
      if(afl->is_top_ranked[i] && afl->reach_bits_count_top_ranked[i]){//&& afl->reach_bits_count_top_ranked[i] >= limit
        last_evidence[i] = -1;
        fprintf(file, "%d ", i);
      }
    }
  }
  fprintf(file, "\n");
  fclose(file);
  for(int i = 0;i < target_count;i++){
    if(afl->trigger_bits_count[i]) last_evidence[i] = 1;
    afl->is_top_ranked[i] = 0;
  }
  int cnt = 0;
  for(int i = 0;i < target_count;i++){
    cnt += afl->reach_bits_count[i] && last_evidence[i] == 0;
  }
  if(cnt == 0){
    for(int i = 0;i < target_count;i++){
      last_evidence[i] = afl->reach_bits_count_top_ranked[i] = 0;
    }
    update_rank(afl);
    return;
  }
  runBP(afl);
  std::vector<std::pair<int, int> > v;
  for(int i = 0;i < target_count;i++){
    if(afl->reach_bits_count[i]){
      if(last_evidence[i] == 0) v.emplace_back(rank[i], i);
    }
  }
  std::sort(v.begin(), v.end());
  static int query_tot = 0;
  // char fn[256];
  snprintf(fn, sizeof(fn), "%s/reach_rank%d.out", afl->out_dir, ++query_tot);
  FILE *rank_out = fopen(fn, "w");
  for(auto it : v){
    fprintf(rank_out, "%d %d %d %d\n", it.second, last_evidence[it.second], afl->reach_bits_count[it.second], afl->reach_bits_count_top_ranked[it.second]);
  }
  for(int i = 0;i < target_count;i++){
    if(afl->reach_bits_count[i] && last_evidence[i] == -1){
      fprintf(rank_out, "%d %d %d %d\n", i, last_evidence[i], afl->reach_bits_count[i], afl->reach_bits_count_top_ranked[i]);
    }
  }
  fclose(rank_out);
  for(int i = 0; i < std::min(int(reach_count * TOP_RANKED_RATIO + 0.5), (int)v.size());i++){
    afl->is_top_ranked[v[i].second] = 1;
  }
}

void get_target_count(afl_state_t *afl){
  afl->target_count = 0;
  std::string dbg_path = get_tmp_dir() + "/dbg_bug.csv";
  FILE *dbg_bug = fopen(dbg_path.c_str(), "r");
  if (!dbg_bug) {
    fprintf(stderr, "[Bayzzer] ERROR: failed to open %s.\n", dbg_path.c_str());
    exit(1);
  }
  char s[1024];
  while(fscanf(dbg_bug, "%1023s", s) != EOF) afl->target_count++;
  fclose(dbg_bug);
}

void add_to_vector(u32 length) {
  seed_length.push_back(length);
}

u32 get_pos_length(u32 pos) {
  sort(seed_length.begin(), seed_length.end());
  return seed_length[pos];
}

#ifdef __cplusplus
}
#endif 

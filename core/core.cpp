// DRNAS CORE: one process, shared certified clauses, one monotonic solve budget.
#include <bits/stdc++.h>
#include <filesystem>
#include <unistd.h>
#include <openssl/evp.h>
#include "operator.hpp"
#include "symbolic_operator.hpp"
#include "vendor/unified/discovery_reason.hpp"
#include "vendor/unified/affine_domains.hpp"
#include "vendor/unified/factor_reason.hpp"
#include "vendor/unified/projection.hpp"
#include "vendor/structural/src/pcmax_capacity.hpp"
#include "vendor/structural/src/pcmax_clause_hall.hpp"
#include "vendor/structural/src/hall3_guard.hpp"
#include "vendor/structural/src/math4_xor_unit.hpp"
namespace fusion_kernel {
#include "vendor/fusion/native.cpp"
}
namespace general_kernel {
#include "vendor/general/general14.cpp"
}
#include "affine_sparse.hpp"
#include "regional.hpp"
#include "communities.hpp"
using namespace std;
namespace fs = std::filesystem;
using C=vector<int>; using F=vector<C>; using Clock=chrono::steady_clock;
using Time=Clock::time_point;
static string read_file(const fs::path& p) {
    ifstream in(p,ios::binary); if(!in)throw runtime_error("cannot read "+p.string());
    string s((istreambuf_iterator<char>(in)),{});
    if(in.bad())throw runtime_error("read failed"); return s;
}
static void write_file(const fs::path& p,const string& s) {
    ofstream out(p,ios::binary);out<<s;out.close();
    if(!out)throw runtime_error("cannot write "+p.string());
}
static string clauses_text(const F& cs) {
    ostringstream o;for(const C& c:cs){for(int l:c)o<<l<<' ';o<<"0\n";}return o.str();
}
static F parse_proof(const string& text,int n) {
    F out;istringstream in(text);string line;
    while(getline(in,line)){
        istringstream s(line);long long l;C c;bool zero=false;
        while(s>>l){if(!l){zero=true;string extra;if(s>>extra)throw runtime_error("proof trailing data");break;}
            if(l>n||l< -n)throw runtime_error("proof literal");c.push_back(int(l));}
        if(!zero)throw runtime_error("incomplete proof");out.push_back(move(c));
    }return out;
}
struct Scratch {
    fs::path dir;
    Scratch(){string t=(fs::temp_directory_path()/"drnas-core-XXXXXX").string();vector<char>b(t.begin(),t.end());b.push_back(0);
        char* p=mkdtemp(b.data());if(!p)throw runtime_error("temporary directory");dir=p;}
    ~Scratch(){error_code ec;fs::remove_all(dir,ec);}
};
struct Core {
    toolbox::Input original;
    F all,ledger,proof_db; set<C> known,active_known;
    Time start=Clock::now(),deadline;
    double seconds;bool memory=false,no_share=false,free_reason=false,regional=false,regional2=false,regional3=false,regional4=false,regional5=false;
    int boundary_banks=0,boundary_models=0,boundary_alternatives=0,boundary_joined=0,boundary_merges=0,boundary_tables=0;
    long long affine_block_trials=0,affine_block_moves=0,affine_block_states=0;
    int affine_factors=0,affine_trivial=0,affine_max_block=0;
    int community_groups=0,community_cut=0,community_local_solved=0,community_passes=0,community_best=-1,community_max=0;
    int affine_equations=0,affine_rank=0,affine_free=0,affine_best=-1,affine_restarts=0;
    long long affine_moves=0,affine_work=0;size_t affine_entries=0,affine_basis=0;
    int regional_eliminated=0,regional_generated=0,regional_blocked=0,regional_components=0,regional_boundary=0;size_t regional_residual=0;
    string free_profile="narrow";
    long long free_pairs=0,free_novel=0;int free_rounds=0,free_width=2,free_revisits=0;
    Scratch tmp;
    string method="limits",format="none",artifact;
    long long shared=0,rejected_by_budget=0,fb_messages=0,mem_saved=0,mem_activated=0;
    int projected_variables=0;uint64_t repair_flips=0;
    toolbox::AlgebraStats algebra;
    toolbox::UnifiedStats unified;
    toolbox::CaseStats cases;
    toolbox::AdaptiveStats adaptive;
    toolbox::DiscoveryStats discovery;
    toolbox::FactorStats factors;
    explicit Core(double s):seconds(s){deadline=start+chrono::duration_cast<Clock::duration>(chrono::duration<double>(s));}
    double left()const{return max(0.0,chrono::duration<double>(deadline-Clock::now()).count());}
    Time budget(double fraction,double cap=1e30)const{return min(deadline,toolbox::after(min(cap,left()*fraction)));}
    bool model(toolbox::Model m,const string& name){
        if(m.size()!=size_t(original.n+1)||!toolbox::satisfied(original.cs,m))return false;
        ostringstream o;o<<"v ";for(int i=1;i<=original.n;++i)o<<(m[i]==1?i:-i)<<' ';o<<"0\n";
        artifact=o.str();format="MODEL";method=name;return true;
    }
    // The only cross-kernel messages are independently RUP-checked additions.
    // Keep source clauses: eliminated-variable state never crosses this boundary.
    bool absorb(const F& additions,const F& messages,Time until){
        fusion_kernel::AssumptionPropagator checker(proof_db,original.n);
        for(C c:additions){
            if(Clock::now()>=until||ledger.size()>=120000){++rejected_by_budget;break;}
            c=fusion_kernel::norm(move(c));
            if(!known.count(c)){
                C neg;for(int l:c)neg.push_back(-l);
                if(checker.run(neg))throw runtime_error("invalid inter-kernel RUP message");
                ledger.push_back(c);proof_db.push_back(c);known.insert(c);checker.index_next();
            }
            if(c.empty()){if(ledger.empty()||!ledger.back().empty())ledger.push_back({});
                artifact=clauses_text(ledger);format="DRUP";method="shared_closure";return true;}
        }
        // Proof helpers stay in the ledger. Only explicitly exported consequences
        // become active: injecting the whole proof trace swamps later kernels.
        for(C c:messages){
            if(all.size()>=160000||Clock::now()>=until)break;
            c=fusion_kernel::norm(move(c));
            if(known.count(c)&&active_known.insert(c).second){all.push_back(move(c));++shared;}
        }
        return false;
    }
    // Bounded non-eliminating resolution: keep all source constraints, choose
    // pivots by frontier cost, adapt width to measured novelty, audit every fact.
    int freedom_rounds(double fraction){
        if(!free_reason||original.n>5000||all.size()>20000||left()<.015)return 0;
        auto stop=budget(fraction,.55);
        size_t frontier=0;int width=free_profile=="wide"?6:free_profile=="bridge"?4:2;
        for(int epoch=0;epoch<6&&Clock::now()<stop&&all.size()<=20000;++epoch){
            ++free_rounds;free_width=max(free_width,width);
            vector<vector<int>> pos(original.n+1),neg(original.n+1);
            for(int i=0;i<int(all.size());++i)for(int l:all[i])
                (l>0?pos[l]:neg[-l]).push_back(i);
            vector<pair<long long,int>> order;
            for(int v=1;v<=original.n;++v){
                auto &p=pos[v],&q=neg[v];
                long long cost=1LL*p.size()*q.size();
                if(cost&&cost<=4096&&(p.back()>=int(frontier)||q.back()>=int(frontier)))
                    order.push_back({free_profile=="bridge"?-min<long long>(p.size(),q.size())*4096+cost:cost,v});
            }
            sort(order.begin(),order.end());
            F batch;set<C> fresh;long long scans=0;
            for(auto [cost,v]:order){
                if(Clock::now()>=stop||scans>=24000||batch.size()>=512)break;
                for(int a:pos[v]){
                    if(Clock::now()>=stop||scans>=24000||batch.size()>=512)break;
                    for(int b:neg[v]){
                        if(Clock::now()>=stop||scans>=24000||batch.size()>=512)break;
                        ++scans;
                        if(size_t(a)<frontier&&size_t(b)<frontier)continue;
                        ++free_pairs;
                        C r;for(int l:all[a])if(l!=v)r.push_back(l);
                        for(int l:all[b])if(l!=-v)r.push_back(l);
                        sort(r.begin(),r.end());r.erase(unique(r.begin(),r.end()),r.end());
                        if(r.size()>size_t(width))continue;
                        bool taut=false;for(int l:r)if(binary_search(r.begin(),r.end(),-l)){taut=true;break;}
                        if(taut)continue;
                        r=fusion_kernel::norm(move(r));
                        if(known.count(r)||!fresh.insert(r).second)continue;
                        batch.push_back(r);
                        if(r.empty())break;
                    }
                }
            }
            size_t before=all.size();
            if(!batch.empty()&&absorb(batch,batch,stop)){
                method="freedom_resolution";return 20;
            }
            size_t gain=all.size()-before;free_novel+=gain;
            if(gain){frontier=before; if(gain>=32)width=max(2,width-1);}
            else if(width<6){width+=2;frontier=0;}
            else break;
            if(gain&&left()>.003){
                toolbox::Propagator p(original.n,all);
                if(!p.consistent()){
                    if(absorb(F{C{}},F{},stop)){method="freedom_root";return 20;}
                }else for(int bit:{0,1}){
                    toolbox::Model m(original.n+1,int8_t(bit));
                    for(int v=1;v<=original.n;++v)if(p.state[v]>=0)m[v]=p.state[v];
                    if(model(m,"freedom_closure_model"))return 10;
                }
            }
        }
        return 0;
    }
    int relations(){
        if(no_share||original.n>50000||all.size()>160000||left()<.003)return 0;
        auto path=tmp.dir/"relations.rup";toolbox::Proof p(path.string());
        if(free_reason){for(const C& c:ledger)p.add(c);p.out.flush();}
        auto active=free_reason?all:original.cs;toolbox::Model fixed(original.n+1,-1);
        bool consistent=toolbox::reduce_root(original.n,active,fixed,p);
        if(consistent)consistent=toolbox::cooperate(original.n,active,fixed,p,budget(.18,.7),cases,unified,4);
        if(consistent&&!active.empty()&&left()>.04){
            consistent=toolbox::factor_stage(original,active,fixed,p,budget(.12,.35),factors,2);
            if(consistent)consistent=toolbox::reduce_root(original.n,active,fixed,p);
        }
        p.out.flush();
        if(absorb(parse_proof(read_file(path),original.n),active,budget(.08,.2)))return 20;
        if(consistent)for(int bit:{0,1}){toolbox::Model m(original.n+1,int8_t(bit));
            for(int i=1;i<=original.n;++i)if(fixed[i]>=0)m[i]=fixed[i];
            if(model(m,"shared_closure_model"))return 10;}
        return 0;
    }
    int fusion(){
        fusion_kernel::Input f{original.n,int(all.size()),all};
        for(C& c:f.c)c=fusion_kernel::norm(move(c));
        auto a=fusion_kernel::fusion_solve(f,budget(.52),true,0);
        if(a.status==1){toolbox::Model m(original.n+1);for(int v=1;v<=original.n;++v)m[v]=a.model[v]>0;
            if(!model(m,"fusion_"+a.method))throw runtime_error("fusion model rejected");return 10;}
        if(a.status==-1){
            if(!a.capacity_source.empty()){
                // Capacity evidence is accepted only when it cites original clauses.
                set<C> source;for(C c:original.cs)source.insert(fusion_kernel::norm(move(c)));
                for(C c:a.capacity_source)if(!source.count(fusion_kernel::norm(move(c))))return 0;
                artifact="drnas-capacity-v1\n"+clauses_text(a.capacity_source);format="CAPACITY";method="fusion_capacity";return 20;
            }
            F proof=ledger;proof.insert(proof.end(),a.proof.begin(),a.proof.end());
            if(proof.empty()||!proof.back().empty())throw runtime_error("missing fusion terminal proof");
            artifact=clauses_text(proof);format="DRUP";method="fusion_"+a.method;return 20;
        }return 0;
    }
    int discover(){
        if(no_share||original.n>1500||all.size()>10000||left()<.06)return 0;
        auto path=tmp.dir/"discovery.rup";toolbox::Proof p(path.string());
        // The discovery loader sees the common ledger, not a new empty memory.
        for(const C& c:ledger)p.add(c);p.out.flush();
        toolbox::Input f{original.n,all};for(C& c:f.cs)toolbox::normalize(c);
        toolbox::Model answer;
        auto stop=budget(.50,.6);
        auto work=f.cs;toolbox::Model fixed(original.n+1,-1);
        bool consistent=toolbox::reduce_root(f.n,work,fixed,p);
        if(consistent){
            auto part=[&](double fraction){return min(stop,toolbox::after(max(0.0,chrono::duration<double>(stop-Clock::now()).count()*fraction)));};
            toolbox::Projection projection(f.n,work);
            consistent=projection.run(p,part(.25));projected_variables=projection.projected;
            work=projection.residual();
            if(consistent&&projection.projected>0&&!work.empty())
                consistent=toolbox::cooperate(f.n,work,fixed,p,part(.20),cases,unified,2);
            if(consistent){
                toolbox::Model m(f.n+1,0);vector<int> balance(f.n+1);
                for(const C& c:work)for(int l:c)balance[abs(l)]+=l>0?1:-1;
                for(int v=1;v<=f.n;++v)m[v]=fixed[v]>=0?fixed[v]:balance[v]>0;
                bool good=toolbox::satisfied(work,m)||toolbox::repair(f.n,work,m,part(.35),repair_flips);
                if(good){
                    for(int v=1;v<=f.n;++v)if(fixed[v]>=0)m[v]=fixed[v];
                    projection.reconstruct(m);
                    for(int v=1;v<=f.n;++v)if(fixed[v]>=0)m[v]=fixed[v];
                    if(model(m,"unified_projection_model"))return 10;
                }
            }
        }
        auto r=consistent?toolbox::adaptive_tail(f,work,p,stop,true,answer,adaptive):toolbox::TailResult::unsat;
        if(r==toolbox::TailResult::sat&&model(answer,"adaptive_model"))return 10;
        if(r!=toolbox::TailResult::unsat&&Clock::now()<stop)
            toolbox::discovery_tail(f,f.cs,p,stop,discovery);
        p.out.flush();
        F proof=parse_proof(read_file(path),original.n),messages;
        for(const C& c:proof)if(c.size()<=3&&messages.size()<1024)messages.push_back(c);
        if(absorb(proof,messages,budget(.1,.1)))return 20;
        return 0;
    }
    int general(){
        if(original.n>10000||all.size()>100000||left()<.003)return 0;
        auto source=tmp.dir/"shared.cnf",cert=tmp.dir/"general.cert";
        write_file(source,"p cnf "+to_string(original.n)+" "+to_string(all.size())+"\n"+clauses_text(all));
        general_kernel::Runner r;r.output=cert.string();r.mode=memory?"memory":"contract";
        int rc=0;
        try{rc=r.run(source.string(),max(1,int(left()*950)));}
        catch(general_kernel::Limit&){}
        catch(general_kernel::proj::rel::Stop&){}
        catch(general_kernel::table::Stop&){}
        fb_messages=r.fb_messages;mem_saved=r.memory_messages.size();mem_activated=r.memory_activated.size();
        if(rc==10){auto a=r.model_file(cert.string());toolbox::Model m(original.n+1);
            for(int v=1;v<=original.n;++v)m[v]=a[v];
            if(!model(m,"general_"+r.stage))throw runtime_error("general model rejected");return 10;}
        if(rc==20){
            auto suffix=read_file(cert);string header="g11-symbolic-v1\n";
            if(suffix.rfind(header,0)==0){artifact=header+clauses_text(ledger)+suffix.substr(header.size());format="RUP+SYMBOLIC";}
            else{artifact=clauses_text(ledger)+suffix;format="DRUP";}
            method="general_"+r.stage;return 20;
        }return 0;
    }
    int solve(const string& input){
        string raw=read_file(input);original=toolbox::parse(raw);
        if(original.n>2000000||original.cs.size()>10000000)throw runtime_error("input resource limit");
        unsigned char bytes[EVP_MAX_MD_SIZE];unsigned count=0;
        if(!EVP_Digest(raw.data(),raw.size(),bytes,&count,EVP_sha256(),nullptr)||count!=32)throw runtime_error("SHA256");
        ostringstream hash;hash<<hex<<setfill('0');for(unsigned i=0;i<count;++i)hash<<setw(2)<<unsigned(bytes[i]);
        if(regional5){
            auto c=core_communities::solve(original,budget(original.n>5000?.88:.10,30.0),true);
            community_groups=c.groups;community_cut=c.cut;community_local_solved=c.local_solved;
            community_passes=c.passes;community_best=c.best;community_max=c.max_group;
            boundary_banks=c.banks;boundary_models=c.bank_models;boundary_alternatives=c.alternatives;
            boundary_joined=c.joined;boundary_merges=c.merges;boundary_tables=c.table_attempts;
            if(!c.model.empty()&&model(std::move(c.model),"regional5_boundary_model"))return 10;
            if(left()<.005)return 0;
        }
        if(regional4){
            // Use the exact affine factor graph first. Reserve time for the
            // successful wide inference path on dense 1000-variable inputs.
            auto a=core_affine::solve(original,budget(original.n>5000?.55:.20,10.0),true,true);
            affine_equations=a.equations;affine_rank=a.rank;affine_free=a.free;affine_best=a.best;
            affine_restarts=a.restarts;affine_moves=a.moves;affine_work=a.work;
            affine_entries=a.direction_entries;affine_basis=a.basis_entries;
            affine_block_trials=a.block_trials;affine_block_moves=a.block_moves;affine_block_states=a.block_states;
            affine_factors=a.affine_factors;affine_trivial=a.affine_trivial;affine_max_block=a.max_block;
            if(!a.model.empty()&&model(std::move(a.model),"regional4_affine_block_model"))return 10;
            if(original.n>5000&&left()>.02){
                auto c=core_communities::solve(original,budget(.80,20.0));
                community_groups=c.groups;community_cut=c.cut;community_local_solved=c.local_solved;
                community_passes=c.passes;community_best=c.best;community_max=c.max_group;
                if(!c.model.empty()&&model(std::move(c.model),"regional4_community_model"))return 10;
            }
            if(left()<.005)return 0;
        }
        if(regional3){
            // Keep wide inference available on dense instances. Only expend a
            // short affine slice if no low-cut partition is found.
            auto c=core_communities::solve(original,budget(original.n>5000?.78:.14,20.0));
            community_groups=c.groups;community_cut=c.cut;community_local_solved=c.local_solved;
            community_passes=c.passes;community_best=c.best;community_max=c.max_group;
            if(!c.model.empty()&&model(std::move(c.model),"regional3_community_model"))return 10;
            auto a=core_affine::solve(original,budget(original.n>5000?.65:.16,5.0),true);
            affine_equations=a.equations;affine_rank=a.rank;affine_free=a.free;affine_best=a.best;
            affine_restarts=a.restarts;affine_moves=a.moves;affine_work=a.work;
            affine_entries=a.direction_entries;affine_basis=a.basis_entries;
            if(!a.model.empty()&&model(std::move(a.model),"regional3_weighted_model"))return 10;
            if(left()<.005)return 0;
        }
        if(regional2){
            auto a=core_affine::solve(original,budget(.52,10.0));
            affine_equations=a.equations;affine_rank=a.rank;affine_free=a.free;affine_best=a.best;
            affine_restarts=a.restarts;affine_moves=a.moves;affine_work=a.work;
            affine_entries=a.direction_entries;affine_basis=a.basis_entries;
            if(!a.model.empty()&&model(std::move(a.model),"regional2_affine_model"))return 10;
            if(left()<.005)return 0;
        }
        if(regional){
            auto r=core_regional::solve(original,hash.str(),budget(.65),regional2);
            regional_eliminated=r.eliminated;regional_generated=r.generated;regional_blocked=r.blocked;
            regional_components=r.components;regional_boundary=r.max_boundary;regional_residual=r.residual;
            if(r.status==20){artifact=std::move(r.proof);format="REGIONAL-RES";method="regional_resolution";return 20;}
            if(r.status==10&&model(std::move(r.model),"regional_reconstruction"))return 10;
            if(left()<.005)return 0;
        }
        all=original.cs;for(C& c:all)c=fusion_kernel::norm(move(c));known.insert(all.begin(),all.end());
        proof_db=all;active_known=known;
        for(int bit:{0,1})if(model(toolbox::Model(original.n+1,int8_t(bit)),"constant_model"))return 10;
        if(free_reason){int rc=freedom_rounds(.22);if(rc)return rc;}
        toolbox::Model seed;
        auto gf2=pcmax::math4::xor_unit(original.cs,original.n,hash.str(),min({left(),.25,seconds*.08}),&seed);
        if(gf2.verified){artifact=gf2.certificate_json+"\n";format="GF2";method="structural_GF2";return 20;}
        if(!seed.empty()&&model(seed,"structural_GF2_model"))return 10;
        if(count_if(original.cs.begin(),original.cs.end(),[](const C& c){return c.size()==2;})>=2){
            pcmax::Options opts;opts.seconds=min({left(),.1,seconds*.05});
            auto hall=pcmax::analyze_clause_hall(original.cs,original.n,hash.str(),opts);
            if(hall.verified){artifact=hall.certificate_json+"\n";format="HALL";method="structural_Hall";return 20;}
        }
        toolbox::Model m;
        if(toolbox::finite3_model(original,m,budget(.20,2.5),algebra)&&model(m,"GF3_domains"))return 10;
        toolbox::Propagator root_closure(original.n,original.cs);
        if(!root_closure.consistent()){artifact="0\n";format="DRUP";method="root_conflict";return 20;}
        toolbox::Model root=root_closure.state;
        if(toolbox::circuit_affine_model(original,root,m,budget(.68),algebra)&&
           model(m,algebra.word.recovered&&algebra.word.candidates?"word_lift_circuit":"affine_circuit"))return 10;
        int rc=relations();if(rc)return rc;
        if(free_reason&&shared>0&&left()>.04){++free_revisits;rc=freedom_rounds(.15);if(rc)return rc;}
        rc=fusion();if(rc)return rc;
        auto prior=shared;
        rc=discover();if(rc)return rc;
        if(free_reason&&shared>prior&&left()>.06){
            ++free_revisits;rc=relations();if(rc)return rc;
            if(left()>.04){rc=freedom_rounds(.2);if(rc)return rc;}
        }
        return general();
    }
    void report(int rc)const{
        cout<<"c {\"version\":\"0.1.2\",\"method\":\""<<method<<"\",\"certificate\":\""<<format
            <<"\",\"shared_clauses\":"<<shared<<",\"share_budget_stops\":"<<rejected_by_budget
            <<",\"relation_pairs\":"<<unified.pairs<<",\"feedback_messages\":"<<fb_messages
            <<",\"proof_helpers\":"<<ledger.size()<<",\"active_clauses\":"<<all.size()
            <<",\"unified_projected\":"<<projected_variables<<",\"unified_repair_flips\":"<<repair_flips
            <<",\"factor_messages\":"<<factors.novel<<",\"factor_projections\":"<<factors.projections
            <<",\"memory_saved\":"<<mem_saved<<",\"memory_activated\":"<<mem_activated
            <<",\"components\":"<<fusion_kernel::stats.component_groups<<",\"split_nodes\":"<<fusion_kernel::stats.split_nodes
            <<",\"gf3_domains\":"<<algebra.domains<<",\"affine_gates\":"<<algebra.gates
            <<",\"word_recovered\":"<<algebra.word.recovered<<",\"word_candidates\":"<<algebra.word.candidates
            <<",\"freedom_profile\":\""<<free_profile<<"\""
            <<",\"boundary_banks\":"<<boundary_banks<<",\"boundary_models\":"<<boundary_models
            <<",\"boundary_alternatives\":"<<boundary_alternatives<<",\"boundary_joined\":"<<boundary_joined
            <<",\"boundary_merges\":"<<boundary_merges<<",\"boundary_tables\":"<<boundary_tables
            <<",\"community_groups\":"<<community_groups<<",\"community_cut\":"<<community_cut
            <<",\"community_local_solved\":"<<community_local_solved<<",\"community_passes\":"<<community_passes
            <<",\"community_best_unsatisfied\":"<<community_best<<",\"community_max_group\":"<<community_max
            <<",\"affine_factors\":"<<affine_factors<<",\"affine_trivial\":"<<affine_trivial
            <<",\"affine_block_trials\":"<<affine_block_trials<<",\"affine_block_moves\":"<<affine_block_moves
            <<",\"affine_block_states\":"<<affine_block_states<<",\"affine_max_block\":"<<affine_max_block
            <<",\"affine_equations\":"<<affine_equations<<",\"affine_rank\":"<<affine_rank
            <<",\"affine_free\":"<<affine_free<<",\"affine_best_unsatisfied\":"<<affine_best
            <<",\"affine_restarts\":"<<affine_restarts<<",\"affine_moves\":"<<affine_moves
            <<",\"affine_work\":"<<affine_work<<",\"affine_direction_entries\":"<<affine_entries<<",\"affine_basis_entries\":"<<affine_basis
            <<",\"regional_eliminated\":"<<regional_eliminated<<",\"regional_generated\":"<<regional_generated
            <<",\"regional_blocked\":"<<regional_blocked<<",\"regional_components\":"<<regional_components
            <<",\"regional_boundary\":"<<regional_boundary<<",\"regional_residual\":"<<regional_residual
            <<",\"freedom_rounds\":"<<free_rounds<<",\"freedom_pairs\":"<<free_pairs
            <<",\"freedom_novel\":"<<free_novel<<",\"freedom_width\":"<<free_width
            <<",\"freedom_revisits\":"<<free_revisits
            <<",\"elapsed_s\":"<<chrono::duration<double>(Clock::now()-start).count()<<"}\n";
        cout<<"s "<<(rc==10?"SATISFIABLE":rc==20?"UNSATISFIABLE":"UNKNOWN")<<'\n';
    }
};
#ifdef __linux__
#include <linux/filter.h>
#include <linux/seccomp.h>
#include <sys/prctl.h>
#include <sys/syscall.h>
#include <cerrno>
static bool learning_no_child_exec(){
    sock_filter code[]={
        BPF_STMT(BPF_LD|BPF_W|BPF_ABS,offsetof(seccomp_data,nr)),
        BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,SYS_execve,2,0),
        BPF_JUMP(BPF_JMP|BPF_JEQ|BPF_K,SYS_execveat,1,0),
        BPF_STMT(BPF_RET|BPF_K,SECCOMP_RET_ALLOW),
        BPF_STMT(BPF_RET|BPF_K,SECCOMP_RET_ERRNO|EPERM)
    };
    sock_fprog f{static_cast<unsigned short>(sizeof(code)/sizeof(code[0])),code};
    return !prctl(PR_SET_NO_NEW_PRIVS,1,0,0,0)
        && !prctl(PR_SET_SECCOMP,SECCOMP_MODE_FILTER,&f,0,0);
}
#else
static bool learning_no_child_exec(){return false;}
#endif
int main(int argc,char** argv){
    try{
        if(getenv("DRNAS_LEARNING_NO_EXEC") && !learning_no_child_exec())throw runtime_error("structural learning exec guard unavailable");
        if(argc<3||argc>5)throw runtime_error("usage: drnas-core INPUT.cnf|INPUT.op|INPUT.sop EVIDENCE [seconds [default|memory|no-share|freedom|regional|regional2|regional3|regional4|regional5]]");
        double seconds=5;if(argc>=4){size_t used;seconds=stod(argv[3],&used);if(used!=strlen(argv[3]))throw runtime_error("invalid budget");}
        if(!isfinite(seconds)||seconds<=0||seconds>86400)throw runtime_error("invalid budget");
        string mode=argc==5?argv[4]:"default";
        if(mode!="default"&&mode!="memory"&&mode!="no-share"&&mode!="freedom"&&mode!="regional"&&mode!="regional2"&&mode!="regional3"&&mode!="regional4"&&mode!="regional5")throw runtime_error("invalid mode");
        fs::path out=argv[2];
        if(fs::exists(out)&&fs::equivalent(argv[1],out))throw runtime_error("evidence must differ from input");
        if(fs::exists(out))throw runtime_error("evidence already exists; choose a new path");
        { std::ifstream probe(argv[1],std::ios::binary);std::string p,kind; if(probe>>p>>kind && p=="p" && (kind=="op"||kind=="sop")){if(mode!="default")throw runtime_error("operator requires default mode");return kind=="op"?core_operator::run(read_file(argv[1]),out,seconds):core_symbolic::run(read_file(argv[1]),out,seconds);} }
        Core core(seconds);core.memory=mode=="memory";core.no_share=mode=="no-share";core.free_reason=mode=="freedom"||mode=="regional"||mode=="regional2";core.regional=mode=="regional"||mode=="regional2";core.regional2=mode=="regional2";core.regional3=mode=="regional3";core.regional4=mode=="regional4";core.regional5=mode=="regional5";
        if(core.regional3||core.regional4||core.regional5){core.free_reason=true;core.free_profile="wide";}
        if(core.free_reason)if(const char* hint=getenv("DRNAS_CORE_FREEDOM_PROFILE")){
            string h=hint;if(h=="narrow"||h=="wide"||h=="bridge")core.free_profile=h;
        }
        int rc=core.solve(argv[1]);
        if(core.left()==0){rc=0;core.artifact.clear();core.format="none";core.method="solve_budget";}
        if(rc)write_file(out,core.artifact);
        core.report(rc);return rc;
    }catch(const exception& e){cerr<<"error: "<<e.what()<<'\n';return 2;}
}

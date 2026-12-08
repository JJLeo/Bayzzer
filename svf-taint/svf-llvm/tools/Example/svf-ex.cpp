//===- svf-ex.cpp -- A driver example of SVF-------------------------------------//
//
//                     SVF: Static Value-Flow Analysis
//
// Copyright (C) <2013->  <Yulei Sui>
//

// This program is free software: you can redistribute it and/or modify
// it under the terms of the GNU Affero General Public License as published by
// the Free Software Foundation, either version 3 of the License, or
// (at your option) any later version.

// This program is distributed in the hope that it will be useful,
// but WITHOUT ANY WARRANTY; without even the implied warranty of
// MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
// GNU Affero General Public License for more details.

// You should have received a copy of the GNU Affero General Public License
// along with this program.  If not, see <http://www.gnu.org/licenses/>.
//
//===-----------------------------------------------------------------------===//

/*
 // A driver program of SVF including usages of SVF APIs
 //
 // Author: Yulei Sui,
 */

#include "SVF-LLVM/LLVMUtil.h"
#include "AbstractExecution/SVFIR2ItvExeState.h"
#include "Graphs/SVFG.h"
#include "WPA/Andersen.h"
#include "SVF-LLVM/SVFIRBuilder.h"
#include "Util/CommandLine.h"
#include "Util/Options.h"
#include <bits/stdc++.h>

using namespace std;
using namespace SVF;

/*!
 * An example to query alias results of two LLVM values
 */
SVF::AliasResult aliasQuery(PointerAnalysis* pta, SVFValue* v1, SVFValue* v2)
{
    return pta->alias(v1,v2);
}

/*!
 * An example to print points-to set of an LLVM value
 */
std::string printPts(PointerAnalysis* pta, SVFValue* val)
{

    std::string str;
    std::stringstream rawstr(str);

    NodeID pNodeId = pta->getPAG()->getValueNode(val);
    const PointsTo& pts = pta->getPts(pNodeId);
    for (PointsTo::iterator ii = pts.begin(), ie = pts.end();
            ii != ie; ii++)
    {
        rawstr << " " << *ii << " ";
        PAGNode* targetObj = pta->getPAG()->getGNode(*ii);
        if(targetObj->hasValue())
        {
            rawstr << "(" << targetObj->getValue()->toString() << ")\t ";
        }
    }

    return rawstr.str();

}

/*!
 * An example to query/collect all SVFStmt from a ICFGNode (iNode)
 */
void traverseOnSVFStmt(const ICFGNode* node)
{
    SVFIR2ItvExeState* svfir2ExeState = new SVFIR2ItvExeState(SVFIR::getPAG());
    for (const SVFStmt* stmt: node->getSVFStmts())
    {
        if (const AddrStmt *addr = SVFUtil::dyn_cast<AddrStmt>(stmt))
        {
            svfir2ExeState->translateAddr(addr);
        }
        else if (const BinaryOPStmt *binary = SVFUtil::dyn_cast<BinaryOPStmt>(stmt))
        {
            svfir2ExeState->translateBinary(binary);
        }
        else if (const CmpStmt *cmp = SVFUtil::dyn_cast<CmpStmt>(stmt))
        {
            svfir2ExeState->translateCmp(cmp);
        }
        else if (const LoadStmt *load = SVFUtil::dyn_cast<LoadStmt>(stmt))
        {
            svfir2ExeState->translateLoad(load);
        }
        else if (const StoreStmt *store = SVFUtil::dyn_cast<StoreStmt>(stmt))
        {
            svfir2ExeState->translateStore(store);
        }
        else if (const CopyStmt *copy = SVFUtil::dyn_cast<CopyStmt>(stmt))
        {
            svfir2ExeState->translateCopy(copy);
        }
        else if (const GepStmt *gep = SVFUtil::dyn_cast<GepStmt>(stmt))
        {
            if (gep->isConstantOffset())
            {
                gep->accumulateConstantByteOffset();
                gep->accumulateConstantOffset();
            }
            svfir2ExeState->translateGep(gep);
        }
        else if (const SelectStmt *select = SVFUtil::dyn_cast<SelectStmt>(stmt))
        {
            svfir2ExeState->translateSelect(select);
        }
        else if (const PhiStmt *phi = SVFUtil::dyn_cast<PhiStmt>(stmt))
        {
            svfir2ExeState->translatePhi(phi);
        }
        else if (const CallPE *callPE = SVFUtil::dyn_cast<CallPE>(stmt))
        {
            // To handle Call Edge
            svfir2ExeState->translateCall(callPE);
        }
        else if (const RetPE *retPE = SVFUtil::dyn_cast<RetPE>(stmt))
        {
            svfir2ExeState->translateRet(retPE);
        }
        else
            assert(false && "implement this part");
    }
}


/*!
 * An example to query/collect all successor nodes from a ICFGNode (iNode) along control-flow graph (ICFG)
 */
void traverseOnICFG(ICFG* icfg, const ICFGNode* iNode)
{
    FIFOWorkList<const ICFGNode*> worklist;
    Set<const ICFGNode*> visited;
    worklist.push(iNode);

    /// Traverse along VFG
    while (!worklist.empty())
    {
        const ICFGNode* vNode = worklist.pop();
        for (ICFGNode::const_iterator it = vNode->OutEdgeBegin(), eit =
                    vNode->OutEdgeEnd(); it != eit; ++it)
        {
            ICFGEdge* edge = *it;
            ICFGNode* succNode = edge->getDstNode();
            if (visited.find(succNode) == visited.end())
            {
                visited.insert(succNode);
                worklist.push(succNode);
            }
        }
    }
}

/*!
 * An example to query/collect all the uses of a definition of a value along value-flow graph (VFG)
 */
void traverseOnVFG(const SVFG* vfg, SVFValue* val)
{
    SVFIR* pag = SVFIR::getPAG();

    PAGNode* pNode = pag->getGNode(pag->getValueNode(val));
    const VFGNode* vNode = vfg->getDefSVFGNode(pNode);
    printf("%s---\n", vNode->toString().c_str());
    FIFOWorkList<const VFGNode*> worklist;
    Set<const VFGNode*> visited;
    worklist.push(vNode);

    /// Traverse along VFG
    while (!worklist.empty())
    {
        const VFGNode* vNode = worklist.pop();
        for (VFGNode::const_iterator it = vNode->OutEdgeBegin(), eit =
                    vNode->OutEdgeEnd(); it != eit; ++it)
        {
            VFGEdge* edge = *it;
            VFGNode* succNode = edge->getDstNode();
            if (visited.find(succNode) == visited.end())
            {
                visited.insert(succNode);
                worklist.push(succNode);
            }
        }
    }

    /// Collect all LLVM Values
    for(Set<const VFGNode*>::const_iterator it = visited.begin(), eit = visited.end(); it!=eit; ++it)
    {
        const VFGNode* node = *it;
        // printf("%s---\n", node->toString().c_str());
        /// can only query VFGNode involving top-level pointers (starting with % or @ in LLVM IR)
        // const PAGNode* pNode = vfg->getLHSTopLevPtr(node);
        const SVFValue* val = node->getValue();
        if(val != NULL){
            printf("%s -----\n", val->toString().c_str());
            printf("%lld -----\n", val->getKind());
            printf("%s -----\n", val->getType()->toString().c_str());
            Instruction* instr = (Instruction*)LLVMModuleSet::getLLVMModuleSet()->getLLVMValue(val);
            instr->getType()->print(llvm::outs());
            for(unsigned i = 0;i < instr->getNumOperands();i++) instr->getOperand(i)->getType()->print(llvm::outs());
            puts("--");
            instr->print(llvm::outs());
            for(unsigned i = 0;i < instr->getNumOperands();i++) instr->getOperand(i)->print(llvm::outs());
            puts("--");
            // printf("%d ----\n", ((Instruction*)LLVMModuleSet::getLLVMModuleSet()->getLLVMValue(val))->getOpcode());
        }
    }
}

map<Instruction*, int> nodeId;
vector<vector<int> > taintEdge;
vector<int> isInstr;
map<Instruction*, int> identifer;
int nonUbsanCnt, startCnt;

void addEdge(const VFGNode* startNode){
    queue<const VFGNode*> q;
    set<const VFGNode*> st;
    q.push(startNode), st.insert(startNode);
    // int cnt = 0;
    while(!q.empty()){
        const VFGNode* node = q.front();q.pop();
        // cnt++;
        if(node != startNode && node->getValue() != NULL){
            Instruction* instr = (Instruction*)LLVMModuleSet::getLLVMModuleSet()->getLLVMValue(node->getValue());
            if(strcmp(instr->getOpcodeName(), "<Invalid operator> ") != 0){
                Instruction* startInstr = (Instruction*)LLVMModuleSet::getLLVMModuleSet()->getLLVMValue(startNode->getValue());
                // assert(!instr->isTerminator());
                if(startInstr != instr) taintEdge[nodeId[startInstr]].push_back(nodeId[instr]);
                continue;
            }
        }
        for(auto it = node->OutEdgeBegin();it != node->OutEdgeEnd();++it){
            VFGNode* nextNode = (*it)->getDstNode();
            if(st.count(nextNode)) continue;
            q.push(nextNode), st.insert(nextNode);
        }
    }
    // Instruction* startInstr = (Instruction*)LLVMModuleSet::getLLVMModuleSet()->getLLVMValue(startNode->getValue());
    // taintEdge[nodeId[startInstr]].erase(unique(taintEdge[nodeId[startInstr]].begin(), taintEdge[nodeId[startInstr]].end()), taintEdge[nodeId[startInstr]].end());
    // printf("%d %d--\n", cnt, (int)taintEdge[nodeId[startInstr]].size());
}

// void dfs(const VFGNode* node, const VFGNode* startNode){
//     if(node->getValue() != NULL){
//         Instruction* instr = (Instruction*)LLVMModuleSet::getLLVMModuleSet()->getLLVMValue(node->getValue());
//         if(strcmp(instr->getOpcodeName(), "<Invalid operator> ") != 0){
//             Instruction* startInstr = (Instruction*)LLVMModuleSet::getLLVMModuleSet()->getLLVMValue(startNode->getValue());
//             if(startInstr != instr) taintEdge[nodeId[startInstr]].push_back(nodeId[instr]);
//             return;
//         }
//     }
//     for(auto it = node->OutEdgeBegin();it != node->OutEdgeEnd();++it){
//         VFGNode* nextNode = (*it)->getDstNode();
//         dfs(nextNode, startNode);
//     }
// }

void prune(){
    vector<int> dis(taintEdge.size(), -1);
    vector<vector<int> > reverseEdge(taintEdge.size());
    vector<int> vis(taintEdge.size());
    for(unsigned i = 0;i < taintEdge.size();i++){
        for(auto to : taintEdge[i]){
            reverseEdge[to].push_back(i);
        }
    }
    deque<int> q;
    // for(int i = 0;i < startCnt;i++){
    //     dis[i] = 0, q.push_back(i);//, assert((int)i < nonUbsanCnt);
    // }
    for(unsigned i = nonUbsanCnt;i < taintEdge.size();i++) dis[i] = 0, q.push_back(i);
    while(!q.empty()){
        int x = q.front();q.pop_front();
        // printf("%d--\n", dis[x]);
        for(auto to : reverseEdge[x]){
            if(dis[to] == -1 || dis[to] > dis[x] + isInstr[x]){
                dis[to] = dis[x] + isInstr[x];
                if(isInstr[x]) q.push_back(to);
                else q.push_front(to);
            }
            
        }
    }
    // for(unsigned i = nonUbsanCnt;i < taintEdge.size();i++) if(dis[i]) assert(dis[i] != -1), vis[i] = true, q.push_back(i);
    // while(!q.empty()){
    //     int x = q.front();q.pop_front();
    //     for(auto to : reverseEdge[x]){
    //         if(dis[to] + isInstr[to] != dis[x]) continue;
    //         if(vis[to]) continue;
    //         vis[to] = true, q.push_back(to);
    //     }
    // }
    vector<int> pruneId(taintEdge.size(), -1);
    int cnt = 0;
    for(unsigned i = 0;i < taintEdge.size();i++) if(dis[i] != -1 && isInstr[i]) pruneId[i] = cnt++;
    vector<vector<int> > pruneEdge(cnt);
    for(unsigned i = 0;i < taintEdge.size();i++) if(dis[i] != -1 && isInstr[i]){
        // bool tag = false;
        // for(auto it : nodeId) if(it.second == i) tag = true;
        // if(!tag) printf("%d--\n", i), assert(0);
        queue<int> q;
        set<int> st;
        q.push(i), st.insert(i);
        while(!q.empty()){
            int x = q.front();q.pop();
            if(x != (int)i && isInstr[x]){
                pruneEdge[pruneId[i]].push_back(pruneId[x]);
                continue;
            }
            for(auto to : taintEdge[x]){
                if(dis[to] + isInstr[x] == dis[x] && dis[to] != -1 && !st.count(to)){
                    q.push(to), st.insert(to);
                }
            }
        }
    }
    nonUbsanCnt = pruneId[nonUbsanCnt];
    // for(unsigned i = nonUbsanCnt;i < taintEdge.size();i++){
    //     if(vis[i]){
    //         nonUbsanCnt = pruneId[i];
    //         break;
    //     }
    //     if(i + 1 == taintEdge.size()){
    //         printf("No UBSAN!\n");
    //         assert(0);
    //     }
    // }
    taintEdge = pruneEdge;
    for(auto &it : nodeId) it.second = pruneId[it.second];
}

void addUseEdge(){
    queue<Instruction*> q;
    set<Instruction*> vis;
    for(auto it : nodeId) q.push(it.first), vis.insert(it.first);
    while(!q.empty()){
        Instruction* instr = q.front();q.pop();
        for(User* user : instr->users()) {
            if(Instruction* nextInstr = llvm::dyn_cast<Instruction>(user)){
                if(nextInstr->getOpcode() == Instruction::Call){
                    if(Function* callFunc = llvm::dyn_cast<Function>(nextInstr->getOperand(nextInstr->getNumOperands() - 1))){
                        if(!SVF::SVFUtil::isExtCall((SVFFunction*) LLVMModuleSet::getLLVMModuleSet()->getSVFFunction(callFunc))) continue;
                        string name = callFunc->getName().data();
                        if(name.length() >= 13 && name.substr(0, 13) == "__asan_report") continue;
                    }else{
                        continue;
                    }
                }
                if(!nodeId.count(nextInstr)){
                    nodeId[nextInstr] = taintEdge.size();
                    taintEdge.push_back(vector<int>()), isInstr.push_back(1);
                }
                taintEdge[nodeId[instr]].push_back(nodeId[nextInstr]);
                if(!vis.count(nextInstr)) q.push(nextInstr), vis.insert(nextInstr);
            }
        }
    }
    for(auto &e : taintEdge){
        sort(e.begin(), e.end());
        e.erase(unique(e.begin(), e.end()), e.end());
    }
}

Instruction* getInstruction(const VFGNode* node){
    // if(!(llvm::isa<StmtVFGNode>(node) || llvm::isa<ActualRetVFGNode>(node))) return NULL;
    if(llvm::isa<ActualParmVFGNode>(node) || llvm::isa<FormalParmVFGNode>(node) || llvm::isa<FormalRetVFGNode>(node)) return NULL;
    if(node->getValue() == NULL) return NULL;
    const Value* value = LLVMModuleSet::getLLVMModuleSet()->getLLVMValue(node->getValue());
    return llvm::isa<Instruction>(value) && strcmp(((Instruction*)value)->getOpcodeName(), "<Invalid operator> ") != 0 ? (Instruction*)value : NULL;
}

void taint(const SVFG* vfg){
    // const SVFFunction* main = LLVMModuleSet::getLLVMModuleSet()->getSVFFunction("main");
    SVFIR* pag = SVFIR::getPAG();
    // queue<const VFGNode*> q;
    map<const VFGNode*, int> vfgNodeId;
    // for(unsigned i = 0;i < main->arg_size();i++){
    //     SVFValue* arg = (SVFValue*) main->getArg(i);
    //     PAGNode* pNode = pag->getGNode(pag->getValueNode(arg));
    //     const VFGNode* vNode = vfg->getDefSVFGNode(pNode);
    //     q.push(vNode), vfgNodeId[vNode] = vfgNodeId.size();
    //     Instruction* instr = getInstruction(vNode);
    //     if(instr != NULL) assert(!nodeId.count(instr)), nodeId[instr] = taintEdge.size();
    //     // printf("%s--\n", vNode->toString().c_str());
    //     taintEdge.push_back(vector<int>()), isInstr.push_back(instr != NULL);
    // }
    // vector<string> sourceName;
    // sourceName.emplace_back("scanf");
    // sourceName.emplace_back("getc");
    // sourceName.emplace_back("fgets");
    // sourceName.emplace_back("getchar");
    // sourceName.emplace_back("fread");
    // sourceName.emplace_back("rs");
    // for(auto it : *vfg){
    //     VFGNode* node = it.second;
    //     if(node->getValue() != NULL){
    //         const SVFValue* value = node->getValue();
    //         if(llvm::isa<SVFCallInst>(value) && SVF::SVFUtil::isExtCall(((SVFCallInst*) value)->getCalledFunction())){
    //             // {
    //             //     Instruction* instr = (Instruction*)LLVMModuleSet::getLLVMModuleSet()->getLLVMValue(value);
    //             //     Function* callFunc = (Function*) instr->getOperand(instr->getNumOperands() - 1);
    //             //     string name = callFunc->getName().data();
    //             //     if(name == "getcwd") continue;
    //             //     bool tag = false;
    //             //     for(auto i : sourceName) if(name.find(i) != string::npos){
    //             //         tag = true;
    //             //         break;
    //             //     }
    //             //     if(name.length() > 2 && name.substr(0, 2) == "_Z" && name.find("rs") != string::npos) tag = true;
    //             //     if(!tag) continue;
    //             // }
    //             Instruction* instr = getInstruction(node);
    //             q.push(node), vfgNodeId[node] = vfgNodeId.size();
    //             if(instr != NULL) assert(!nodeId.count(instr)), nodeId[instr] = taintEdge.size();
    //             // instr->print(llvm::outs()), puts("---"), fflush(stdout);
    //             // printf("%s %d--\n", node->toString().c_str(), nodeId[instr]);
    //             taintEdge.push_back(vector<int>()), isInstr.push_back(instr != NULL);
    //         }
    //     }
    // }
    // startCnt = taintEdge.size();
    // while(!q.empty()){
    //     const VFGNode* node = q.front();q.pop();
    for(auto it : *vfg){
        VFGNode* node = it.second;
        if(!vfgNodeId.count(node)){
            vfgNodeId[node] = vfgNodeId.size();
            Instruction* instr = getInstruction(node);
            if(instr != NULL) assert(!nodeId.count(instr)), nodeId[instr] = taintEdge.size();
            taintEdge.push_back(vector<int>()), isInstr.push_back(instr != NULL);
        }
        for(auto it = node->OutEdgeBegin();it != node->OutEdgeEnd();++it){
            VFGNode* nextNode = (*it)->getDstNode();
            if(!vfgNodeId.count(nextNode)){
                // q.push(nextNode);
                vfgNodeId[nextNode] = vfgNodeId.size();
                Instruction* instr = getInstruction(nextNode);
                if(instr != NULL) assert(!nodeId.count(instr)), nodeId[instr] = taintEdge.size();
                // printf("%s %s--\n", node->toString().c_str(), nextNode->toString().c_str());
                taintEdge.push_back(vector<int>()), isInstr.push_back(instr != NULL);
            }
            taintEdge[vfgNodeId[node]].push_back(vfgNodeId[nextNode]);
            // printf("%s %s--\n", node->toString().c_str(), nextNode->toString().c_str());
        }
    }
    addUseEdge();
    nonUbsanCnt = (int)taintEdge.size();
    map<Value*, vector<Instruction*> > blockUbsan;
    int cnt = -1;
    map<Instruction*, string> sourceLoc;
    for(Module& module : LLVMModuleSet::getLLVMModuleSet()->getLLVMModules()){
        for(auto func = module.begin();func != module.end();++func){
            for(auto bb = func->begin();bb != func->end();++bb){
                for(auto instrIt = bb->begin();instrIt != bb->end();++instrIt){
                    cnt++;
                    Instruction* instr = &(*instrIt);
                    // using namespace llvm;
                    // if (DILocation *Loc = instr->getDebugLoc()) {
                    //     unsigned Line = Loc->getLine();
                    //     StringRef File = Loc->getFilename();
                    //     StringRef Dir = Loc->getDirectory();
                    //     if(Dir.str() + "/" + File.str() + ":" + to_string(Line) == "/benchmark/RUNDIR-tcpdump-4.8.1/tcpdump-4.8.1/./print-nfs.c:813"){
                    //         instr->print(llvm::outs()), puts("---"), fflush(stdout);
                    //     }
                    // }
                    if(nodeId.count(instr)){
                        identifer[instr] = cnt;
                        // if(cnt == 3774) instr->print(llvm::outs()), puts("--"), fflush(stdout);
                        continue;
                    }
                    if(instr->getOpcode() == Instruction::Call){
                        Function* callFunc = (Function*) instr->getOperand(instr->getNumOperands() - 1);
                        string name = callFunc->getName().data();
                        BasicBlock *pred = bb->getSinglePredecessor();
                        if(pred && name.length() >= 13 && (name.substr(0, 13) == "__asan_report" || name.substr(0, 13) == "__asan_handle")){
                            // using namespace llvm;
                            // if (DILocation *Loc = instr->getDebugLoc()) {
                            //     unsigned Line = Loc->getLine();
                            //     unsigned Col = Loc->getColumn();
                            //     StringRef File = Loc->getFilename();
                            //     StringRef Dir = Loc->getDirectory();
                            //     if(Line == 0 || Col == 0) continue;
                            //     sourceLoc[instr] = Dir.str() + "/" + File.str() + ":" + to_string(Line);
                            //     // printf("%s\n", sourceLoc[instr].c_str());
                            // } else {
                            //     continue;
                            // }
                            identifer[instr] = cnt;
                            blockUbsan[instr->getParent()].push_back(instr);
                        }
                    }
                }
            }
        }
    }
    for(Module& module : LLVMModuleSet::getLLVMModuleSet()->getLLVMModules()){
        for(auto func = module.begin();func != module.end();++func){
            for(auto bb = func->begin();bb != func->end();++bb){
                for(auto instrIt = bb->begin();instrIt != bb->end();++instrIt){
                    Instruction* instr = &(*instrIt);
                    if(instr->getOpcode() == Instruction::Br || instr->getOpcode() == Instruction::Switch){
                        for(unsigned i = 1;i < instr->getNumOperands();i++){
                            if(blockUbsan.count(instr->getOperand(i))){
                                int from = -1;
                                if(nodeId.count((Instruction*)instr->getOperand(0))){
                                    from = nodeId[(Instruction*)instr->getOperand(0)];
                                }else{
                                    const VFGNode* node = vfg->getDefSVFGNode(pag->getGNode(pag->getValueNode(LLVMModuleSet::getLLVMModuleSet()->getSVFValue(instr->getOperand(0)))));
                                    if(vfgNodeId.count(node)) from = vfgNodeId[node];
                                }
                                if(from != -1){
                                    for(auto to : blockUbsan[instr->getOperand(i)]){
                                        if(!nodeId.count(to)){
                                            nodeId[to] = taintEdge.size();
                                            taintEdge.push_back(vector<int>()), isInstr.push_back(1);
                                        }
                                        taintEdge[from].push_back(nodeId[to]);
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
    }
    if((int)taintEdge.size() == nonUbsanCnt){
        printf("No UBSAN!\n");
        assert(0);
    }
    // printf("%d %d--\n", (int)taintEdge.size(), nonUbsanCnt);
    prune();
    vector<int> newId(taintEdge.size());
    vector<vector<int> > newEdge(taintEdge.size());
    int tot = -1;
    for(Module& module : LLVMModuleSet::getLLVMModuleSet()->getLLVMModules()){
        for(auto func = module.begin();func != module.end();++func){
            for(auto bb = func->begin();bb != func->end();++bb){
                for(auto instrIt = bb->begin();instrIt != bb->end();++instrIt){
                    Instruction* instr = &(*instrIt);
                    if(nodeId.count(instr) && nodeId[instr] != -1 && nodeId[instr] < nonUbsanCnt){
                        newId[nodeId[instr]] = ++tot;
                        nodeId[instr] = tot;
                    }
                }
            }
        }
    }
    for(int i = nonUbsanCnt;i < (int)taintEdge.size();i++) newId[i] = i;
    for(int i = 0;i < (int)taintEdge.size();i++){
        for(auto to : taintEdge[i]){
            newEdge[newId[i]].push_back(newId[to]);
        }
    }
    taintEdge = newEdge;
    for(auto &e : taintEdge){
        sort(e.begin(), e.end());
        e.erase(unique(e.begin(), e.end()), e.end());
    }

    /*
    ofstream identiferOutput("identifer.out");
    identiferOutput << taintEdge.size() << " " << nonUbsanCnt << "\n";
    vector<Instruction*> idInstr(nodeId.size());
    for(auto it : nodeId) if(it.second != -1) idInstr[it.second] = it.first;
    for(int i = 0;i < (int)taintEdge.size();i++){
        identiferOutput << i << " " << identifer[idInstr[i]] << "\n";
    }
    // for(auto it : nodeId){
    //     if(it.second == -1) continue;
    //     assert(!it.first->isTerminator());
    //     identiferOutput << it.second << " " << identifer[it.first] << "\n";
    // }
    identiferOutput.close();
    ofstream sourceOutput("source.out");
    ofstream queryOutput("query.out");
    map<string, int> locId;
    vector<vector<int> > locInstr;
    for(int i = nonUbsanCnt;i < (int)taintEdge.size();i++){
        Instruction* instr = idInstr[i];
        string loc = sourceLoc[instr];
        if(!locId.count(loc)) locId[loc] = locId.size(), locInstr.push_back(vector<int>()), sourceOutput << locId[loc] << " " << loc << "\n";
        locInstr[locId[loc]].push_back(i);
        queryOutput << i << " " << locId[loc] << "\n";
    }
    sourceOutput.close();
    queryOutput.close();
    */

    ofstream identiferOutput("identifer.out");
    identiferOutput << taintEdge.size() << " " << nonUbsanCnt << "\n";
    identiferOutput.close();

    // puts("0"), fflush(stdout);
    // map<int, pair<int, int> > observed;
    // int observedCnt;
    // scanf("%d", &observedCnt);
    // while(observedCnt--){
    //     int x, y, z;scanf("%d%d%d", &x, &y, &z);
    //     observed[x] = {y, z};
    // }
    vector<vector<int> > reverseEdge(taintEdge.size());
    vector<vector<int> > factorGraph(taintEdge.size());
    for(unsigned i = 0;i < taintEdge.size();i++){
        for(auto to : taintEdge[i]){
            reverseEdge[to].push_back(i);
        }
    }
    // for(int i = nonUbsanCnt;i < reverseEdge.size();i++){
    //     if(reverseEdge[i].empty()){
    //         for(auto it : nodeId) if(it.second == i){
    //             it.first->print(llvm::outs());
    //             printf("\n%d--\n", i);
    //         }
    //         assert(0);
    //     }
    // }
    for(unsigned i = 0;i < reverseEdge.size();i++){
        for(auto j : reverseEdge[i]){
            int x = factorGraph.size();
            factorGraph.push_back(vector<int>());
            factorGraph[x].push_back(j);
            factorGraph[i].push_back(x);
        }
        // if(!reverseEdge[i].empty()){
        //     int x = factorGraph.size();
        //     factorGraph.push_back(vector<int>());
        //     factorGraph[i].push_back(x);
        // }
    }
    // int oldCnt = factorGraph.size();
    // ofstream queryOutput("query.out");
    // queryOutput << oldCnt << " " << oldCnt + locInstr.size() - 1 << "\n";
    // queryOutput.close();
    // for(int i = 0;i < (int)locInstr.size();i++){
    //     int x = factorGraph.size();
    //     factorGraph.push_back(vector<int>());
    //     for(auto j : locInstr[i]){
    //         factorGraph[x].push_back(j);
    //     }
        
    // }
    ofstream factorGraphOutput("factor-graph.causal_fg");
    factorGraphOutput << factorGraph.size() << "\n\n";
    for(int i = 0;i < (int)factorGraph.size();i++){
        factorGraphOutput << i << "\n";
        factorGraphOutput.precision(40);
        if(i < (int)taintEdge.size()){// || i >= oldCnt
            if(!factorGraph[i].empty()) factorGraphOutput << "+\n";
            // else factorGraphOutput << "*" << ((observed[i].second + 100.0) / (observed[i].first + observed[i].second + 200)) << "\n";
            else factorGraphOutput << "*0.9\n";
        }else{
            // int j = factorGraph[i][0];
            // factorGraphOutput << "*" << ((observed[j].second + 100.0) / (observed[j].first + observed[j].second + 200)) << "\n";
            
            factorGraphOutput << "*0.9\n";
            // if(!factorGraph[i].empty()) factorGraphOutput << "*0.9\n";
            // else factorGraphOutput << "*0.001\n";
        }
        factorGraphOutput << factorGraph[i].size() << "\n";
        for(auto j : factorGraph[i]) factorGraphOutput << j << " ";
        factorGraphOutput << "\n\n";
    }
    // factorGraphOutput << factorGraph.size() << "\n+\n" << taintEdge.size() - nonUbsanCnt << "\n";
    // for(unsigned i = nonUbsanCnt;i < taintEdge.size();i++) factorGraphOutput << i << " ";
    // factorGraphOutput << "\n\n";
    factorGraphOutput.close();

    // ofstream edgeOutput("edge.out");
    // for(unsigned i = 0;i < taintEdge.size();i++){
    //     edgeOutput << taintEdge[i].size() << " ";
    //     for(auto to : taintEdge[i]){
    //         edgeOutput << to << " ";
    //     }
    //     edgeOutput << "\n";
    // }
    // edgeOutput.close();

    // ofstream taintOutput("taint.out");
    // for(unsigned i = 0;i < taintEdge.size();i++){
    //     for(auto to : taintEdge[i]){
    //         taintOutput << i << " " << to << "\n";
    //     }
    // }
    // taintOutput.close();

    {
        return;
        ofstream nodeOutput("node.out");
        vector<Instruction*> idInstr(nodeId.size());
        for(auto it : nodeId) if(it.second != -1) idInstr[it.second] = it.first;
        int x = 5504;
        queue<int> q;
        q.push(x);
        set<int> st;
        st.insert(x);
        while(!q.empty()){
            int x = q.front();q.pop();
            nodeOutput << x << "\n";
            for(auto to : reverseEdge[x]){
                if(!st.count(to)){
                    st.insert(to);
                    q.push(to);
                    // idInstr[x]->print(llvm::outs()), printf(" -> ");
                    // idInstr[to]->print(llvm::outs()), puts("--"), fflush(stdout);
                }
            }
        }
        nodeOutput.close();
    }

}

void outputICFG(const ICFG* icfg){
    ofstream icfgOutput("icfg.out");
    map<Instruction*, int> instrId;
    vector<Instruction*> idInstr;
    for(Module& module : LLVMModuleSet::getLLVMModuleSet()->getLLVMModules()){
        for(auto func = module.begin();func != module.end();++func){
            // string funcName = func->getName().data();
            for(auto bb = func->begin();bb != func->end();++bb){
                // string bbName = bb->getName().data();
                // if(bbName.empty()) bbName = "@";
                // int cnt = -1;
                for(auto instrIt = bb->begin();instrIt != bb->end();++instrIt){
                    // cnt++;
                    Instruction* instr = &(*instrIt);
                    // icfgOutput << instrId.size() << " " << funcName << " " << bbName << " " << cnt << "\n";
                    // if(funcName == "__stdio_WRITE") instr->print(llvm::outs()), fflush(stdout), puts("---");
                    instrId[instr] = instrId.size();
                    idInstr.push_back(instr);
                }
            }
        }
    }
    // icfgOutput << "-1\n";
    vector<tuple<int, int, int> > edge;
    vector<vector<int> > icfgEdge(instrId.size());
    for(auto it : *icfg){
        ICFGNode* node = it.second;
        if(llvm::isa<IntraICFGNode>(node) || llvm::isa<CallICFGNode>(node)){
            Instruction* instr = (Instruction*) LLVMModuleSet::getLLVMModuleSet()->getLLVMValue(llvm::isa<IntraICFGNode>(node) ? ((IntraICFGNode*) node)->getInst() : ((CallICFGNode*) node)->getCallSite());
            // if(llvm::isa<CallICFGNode>(node)){
            //     instr->print(llvm::outs());
            //     int cnt = 0;
            //     for (auto it = node->OutEdgeBegin(), eit = node->OutEdgeEnd(); it != eit; ++it) cnt++;
            //     printf("  %d--\n", cnt), fflush(stdout);
            // }
            map<ICFGNode*, int> dis;
            queue<ICFGNode*> q;
            q.push(node), dis[node] = 0;
            vector<int> to;
            while(!q.empty()){
                ICFGNode* x = q.front();q.pop();
                if(x != node && (llvm::isa<IntraICFGNode>(x) || llvm::isa<CallICFGNode>(x))){
                    Instruction* nextInstr = (Instruction*) LLVMModuleSet::getLLVMModuleSet()->getLLVMValue(llvm::isa<IntraICFGNode>(x) ? ((IntraICFGNode*) x)->getInst() : ((CallICFGNode*) x)->getCallSite());
                    to.push_back(instrId[nextInstr]);
                    // instr->print(llvm::outs()), printf(" -> "), fflush(stdout), nextInstr->print(llvm::outs()), puts("--"), fflush(stdout);
                    continue;
                }
                for (auto it = x->OutEdgeBegin(), eit = x->OutEdgeEnd(); it != eit; ++it){
                    ICFGEdge* edge = *it;
                    ICFGNode* nextNode = edge->getDstNode();
                    // if(llvm::isa<CallICFGNode>(x) && llvm::isa<RetICFGNode>(nextNode) && !SVFUtil::isExtCall(((CallICFGNode*) x)->getCaller())) continue;
                    if(!dis.count(nextNode)){
                        dis[nextNode] = dis[x] + 1;
                        q.push(nextNode);
                    }
                }
            }
            for(auto i : to){
                edge.emplace_back(instrId[instr], i, to.size() > 1);
                if(nodeId.count(instr) && nodeId[instr] >= nonUbsanCnt) continue;
                icfgEdge[i].push_back(instrId[instr]);
            }
        }
    }
    icfgOutput << edge.size() << "\n";
    for(auto it : edge) icfgOutput << get<0>(it) << " " << get<1>(it) << " " << get<2>(it) << "\n";
    icfgOutput.close();
    // puts("0"), fflush(stdout);
    return;
    map<pair<int, vector<int> >, int> dis;
    queue<pair<int, vector<int> > > q;
    for(int i = nonUbsanCnt;i < (int)taintEdge.size();i++) if(i == 5507){
        for(auto it : nodeId) if(it.second == i){
            int x = instrId[it.first];
            dis[{x, vector<int>()}] = 0;
            q.push({x, vector<int>()});
            break;
        }
    }
    while(!q.empty()){
        pair<int, vector<int> > it = q.front();q.pop();
        int x = it.first;
        vector<int> ctx = it.second;
        for(auto to : icfgEdge[x]){
            vector<int> newCtx = ctx;
            if(idInstr[x]->getFunction() != idInstr[to]->getFunction()){
                Instruction* prev = idInstr[x]->getPrevNonDebugInstruction();
                if(prev != NULL){
                    assert(prev->getOpcode() == Instruction::Call);
                    if(newCtx.size() >= 10) continue;
                    newCtx.push_back(instrId[prev]);
                }else{
                    assert(idInstr[to]->getOpcode() == Instruction::Call);
                    if(!ctx.empty()){
                        if(to != ctx.back()) continue;
                        newCtx.pop_back();
                    }
                }
            }
            pair<int, vector<int> > nxt = make_pair(to, newCtx);
            if(!dis.count(nxt)){
                dis[nxt] = dis[it] + 1;
                q.push(nxt);
            }
        }
    }
    ofstream pathOutput("path.out");
    pathOutput << dis.size() << "\n";
    for(auto it : dis){
        pathOutput << it.first.first << " " << it.first.second.size() << " ";
        for(auto x : it.first.second) pathOutput << x << " ";
        pathOutput << it.second << "\n";
    }
    pathOutput.close();
}



int main(int argc, char ** argv)
{

    std::vector<std::string> moduleNameVec;
    moduleNameVec = OptionBase::parseOptions(
                        2, argv, "Whole Program Points-to Analysis", "[options] <input-bitcode...>"
                    );

    if (Options::WriteAnder() == "ir_annotator")
    {
        LLVMModuleSet::preProcessBCs(moduleNameVec);
    }
    // moduleNameVec.push_back((string)argv[1] + "assembly.ll");
    SVFModule* svfModule = LLVMModuleSet::buildSVFModule(moduleNameVec);

    /// Build Program Assignment Graph (SVFIR)
    SVFIRBuilder builder(svfModule);
    SVFIR* pag = builder.build();

    /// Create Andersen's pointer analysis
    Andersen* ander = AndersenWaveDiff::createAndersenWaveDiff(pag);

    /// Query aliases
    /// aliasQuery(ander,value1,value2);

    /// Print points-to information
    /// printPts(ander, value1);

    /// Call Graph
    PTACallGraph* callgraph = ander->getPTACallGraph();

    /// ICFG
    ICFG* icfg = pag->getICFG();
    icfg->updateCallGraph(callgraph);
    // icfg->dump("icfg");

    /// Value-Flow Graph (VFG)
    VFG* vfg = new VFG(callgraph);

    /// Sparse value-flow graph (SVFG)
    SVFGBuilder svfBuilder(true);
    SVFG* svfg = svfBuilder.buildFullSVFG(ander);
    // for (const auto &it : *svfg){
    //     const VFGNode *node = it.second;
    //     printf("%s\n", node->toString().c_str());
    // }
    // for(const auto it : svfg->getFormalINSVFGNodes(LLVMModuleSet::getLLVMModuleSet()->getSVFFunction("main"))){
    //     cout << it << endl;
    // }
    // freopen(argv[2], "w", stdout);
    taint(svfg);
    // outputICFG(icfg);
    // traverseOnVFG(svfg, (SVFValue*) LLVMModuleSet::getLLVMModuleSet()->getSVFFunction("swap")->getArg(0));

    /// Collect uses of an LLVM Value
    /// traverseOnVFG(svfg, value);


    /// Collect all successor nodes on ICFG
    // for (const auto &it : *icfg)
    // {
    //     const ICFGNode* node = it.second;
    //     traverseOnICFG(icfg, node);
    // }

    // clean up memory
    delete vfg;
    AndersenWaveDiff::releaseAndersenWaveDiff();
    SVFIR::releaseSVFIR();

    // LLVMModuleSet::getLLVMModuleSet()->dumpModulesToFile(".svf.bc");
    SVF::LLVMModuleSet::releaseLLVMModuleSet();

    llvm::llvm_shutdown();
    return 0;
}


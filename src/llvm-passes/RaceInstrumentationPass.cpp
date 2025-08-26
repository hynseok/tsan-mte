#include "llvm/Passes/PassPlugin.h"
#include "llvm/Passes/PassBuilder.h"
#include "llvm/IR/PassManager.h"
#include "llvm/IR/Function.h"
#include "llvm/IR/Instructions.h"
#include "llvm/IR/IRBuilder.h"
#include "llvm/IR/Module.h"
#include "llvm/Support/raw_ostream.h"
#include "llvm/IR/DataLayout.h"
#include "llvm/Analysis/AliasAnalysis.h"
#include "llvm/Analysis/MemoryBuiltins.h"
#include "llvm/Analysis/TargetLibraryInfo.h"
#include "llvm/IR/PatternMatch.h"
#include "llvm/IR/Operator.h"
#include "llvm/Analysis/ValueTracking.h"

using namespace llvm;

static const Value* getUnderlyingObjectFast(const Value* V) {
  SmallVector<const Value*, 1> Objs;
  getUnderlyingObjects(V, Objs);
  if (!Objs.empty()) return Objs.front();
  return getUnderlyingObject(V);
}

struct RaceInstrumentationModulePass : public PassInfoMixin<RaceInstrumentationModulePass> {
  PreservedAnalyses run(Module &M, ModuleAnalysisManager &AM) {
    LLVMContext &Ctx = M.getContext();
    const DataLayout &DL = M.getDataLayout();
    bool modified = false;

    std::vector<std::pair<StringRef, StringRef>> InstFunctions = {
      {"malloc", "tsan_mte_malloc"},
      {"free", "tsan_mte_free"},
      {"pthread_mutex_lock", "tsan_mte_lock"},
      {"pthread_mutex_unlock", "tsan_mte_unlock"}
    };

    for (const auto &P : InstFunctions) {
      if (Function *F = M.getFunction(P.first)) {
        if (F->use_empty()) continue;
        FunctionCallee W = M.getOrInsertFunction(P.second, F->getFunctionType());
        SmallVector<CallBase*, 16> Calls;
        for (User *U : F->users()) {
          if (auto *CB = dyn_cast<CallBase>(U)) {
            if (CB->getCalledOperand()->stripPointerCasts() == F)
            Calls.push_back(CB);
          }
        }
        for (auto *CB : Calls) {
          IRBuilder<> B(CB);
          SmallVector<Value*, 8> Args(CB->args());
          CallInst *NewCI = B.CreateCall(W, Args);
          NewCI->setCallingConv(CB->getCallingConv());
          if (!CB->getType()->isVoidTy()) CB->replaceAllUsesWith(NewCI);
            CB->eraseFromParent();
            modified = true;
          }
      }
    }

    Type *PtrTy = PointerType::get(Ctx, 0);
    FunctionType *PrepFT = FunctionType::get(PtrTy, {PtrTy}, false);
    FunctionCallee PrepLoad  = M.getOrInsertFunction("tsan_mte_prepare_load",  PrepFT);
    FunctionCallee PrepStore = M.getOrInsertFunction("tsan_mte_prepare_store", PrepFT);

    for (Function &F : M) {
      if (F.isDeclaration()) continue;
      SmallVector<Instruction*, 64> Work;
      for (auto &BB : F) for (auto &I : BB)
        if (isa<LoadInst>(&I) || isa<StoreInst>(&I)) Work.push_back(&I);

      for (Instruction *I : Work) {
        IRBuilder<> B(I);
        if (auto *LI = dyn_cast<LoadInst>(I)) {
          if (LI->isAtomic() || LI->isVolatile()) continue;
          Value *Ptr = LI->getPointerOperand();
          const Value *Base = getUnderlyingObjectFast(Ptr);
		      if (isa<AllocaInst>(Base)) continue;
          if (auto *GV = dyn_cast<const GlobalVariable>(Base)) {
    			  if (GV->isConstant()) continue;
          }
          CallInst *NP = B.CreateCall(PrepLoad, {Ptr});
          LI->setOperand(0, NP);
          modified = true;
        } else if (auto *SI = dyn_cast<StoreInst>(I)) {
          if (SI->isAtomic() || SI->isVolatile()) continue;
          Value *Ptr = SI->getPointerOperand();
          const Value *Base = getUnderlyingObjectFast(Ptr);
          if (isa<AllocaInst>(Base)) continue;
          if (auto *GV = dyn_cast<const GlobalVariable>(Base)) {
            if (GV->isConstant()) continue;
          }
          CallInst *NP = B.CreateCall(PrepStore, {Ptr});
          SI->setOperand(1, NP);
          modified = true;
        }
      }
    }

    return modified ? PreservedAnalyses::none() : PreservedAnalyses::all();
  }
};

extern "C" LLVM_ATTRIBUTE_WEAK ::llvm::PassPluginLibraryInfo
llvmGetPassPluginInfo() {
  return {
    LLVM_PLUGIN_API_VERSION, "RaceInstrumentation", "v0.1", [](PassBuilder &PB) {
      PB.registerPipelineParsingCallback(
        [](StringRef Name, ModulePassManager &MPM,
        ArrayRef<PassBuilder::PipelineElement>) {
          if (Name == "race-instrumentation") {
            MPM.addPass(RaceInstrumentationModulePass());
            return true;
          }
          return false;
        }
      );
    }
  };
}

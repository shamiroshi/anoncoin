// Copyright (c) 2026 The Anoncoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or https://www.opensource.org/licenses/mit-license.php .

#ifndef ZCASH_POW_TROMP_SOLVER_H
#define ZCASH_POW_TROMP_SOLVER_H

#ifdef ENABLE_MINING

#include <functional>
#include <vector>

struct eh_HashState;

/**
 * Tromp's Equihash solver, wrapped so it can be called from more than one
 * translation unit.
 *
 * pow/tromp/equi_miner.h defines its state and entry point at namespace scope,
 * so including it twice does not link. Everything that needs the fast solver
 * goes through here instead: the block miner and the one-off genesis miner.
 *
 * The solver is compiled for a single fixed (N, K) -- see pow/tromp/equi.h --
 * so callers must check Supports() before relying on it, and fall back to
 * EhOptimisedSolve otherwise.
 */
namespace tromp {

/** Whether the compiled-in solver matches the chain's Equihash parameters. */
bool Supports(unsigned int n, unsigned int k);

/** The (N, K) this build's solver was compiled for, for error messages. */
unsigned int SolverN();
unsigned int SolverK();

/**
 * Run the solver once over `base_state`, passing each solution to
 * `validBlock` in the same minimal-encoded form EhOptimisedSolve produces, so
 * the two are drop-in interchangeable. Returns true as soon as `validBlock`
 * accepts a solution; false if the run produced none that it wanted.
 */
bool Solve(const eh_HashState& base_state,
           const std::function<bool(std::vector<unsigned char>)>& validBlock);

} // namespace tromp

#endif // ENABLE_MINING

#endif // ZCASH_POW_TROMP_SOLVER_H

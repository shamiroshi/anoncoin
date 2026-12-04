// Copyright (c) 2026 The Anoncoin developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or https://www.opensource.org/licenses/mit-license.php .

#if defined(HAVE_CONFIG_H)
#include "config/bitcoin-config.h"
#endif

#include "pow/tromp_solver.h"

#ifdef ENABLE_MINING

#include "crypto/equihash.h"

// The only place in the tree that may include this header.
#include "pow/tromp/equi_miner.h"

#include <algorithm>

namespace tromp {

bool Supports(unsigned int n, unsigned int k)
{
    return n == WN && k == WK;
}

unsigned int SolverN() { return WN; }
unsigned int SolverK() { return WK; }

bool Solve(const eh_HashState& base_state,
           const std::function<bool(std::vector<unsigned char>)>& validBlock)
{
    equi eq(1);
    eq.setstate(base_state.inner);

    eq.digit0(0);
    eq.xfull = eq.bfull = eq.hfull = 0;
    eq.showbsizes(0);
    for (u32 r = 1; r < WK; r++) {
        (r & 1) ? eq.digitodd(r, 0) : eq.digiteven(r, 0);
        eq.xfull = eq.bfull = eq.hfull = 0;
        eq.showbsizes(r);
    }
    eq.digitK(0);

    // eq.nsols is atomic under EQUIHASH_TROMP_ATOMIC; read it once so the
    // comparison below does not have to deduce a type through the atomic.
    const u32 nsols = eq.nsols;
    for (u32 s = 0; s < std::min(MAXSOLS, nsols); s++) {
        std::vector<uint32_t> indices(PROOFSIZE);
        for (u32 i = 0; i < PROOFSIZE; i++) {
            indices[i] = eq.sols[s][i];
        }
        if (validBlock(GetMinimalFromIndices(indices, DIGITBITS))) {
            return true;
        }
    }
    return false;
}

} // namespace tromp

#endif // ENABLE_MINING

// Copyright (c) 2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin Core developers
// Copyright (c) 2015-2025 The Zcash developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or https://www.opensource.org/licenses/mit-license.php .

#include "chainparams.h"
#include "consensus/merkle.h"
#include "key_io.h"
#include "script/standard.h"
#include "main.h"
#include "crypto/equihash.h"
#ifdef ENABLE_MINING
#include "pow/tromp_solver.h"
#endif

#include "tinyformat.h"
#include "util/system.h"
#include "util/strencodings.h"

#include <assert.h>
#include <algorithm>
#include <cerrno>
#include <chrono>
#include <cstdlib>
#include <limits>
#include <optional>
#include <variant>

#include <boost/assign/list_of.hpp>

#include "chainparamsseeds.h"

static CBlock CreateGenesisBlock(const char* pszTimestamp, const CScript& genesisOutputScript, uint32_t nTime, const uint256& nNonce, const std::vector<unsigned char>& nSolution, uint32_t nBits, int32_t nVersion, const CAmount& genesisReward)
{
    // To create a genesis block for a new chain which is Overwintered:
    //   txNew.nVersion = OVERWINTER_TX_VERSION
    //   txNew.fOverwintered = true
    //   txNew.nVersionGroupId = OVERWINTER_VERSION_GROUP_ID
    //   txNew.nExpiryHeight = <default value>
    CMutableTransaction txNew;
    txNew.nVersion = 1;
    txNew.vin.resize(1);
    txNew.vout.resize(1);
    txNew.vin[0].scriptSig = CScript() << 520617983 << CScriptNum(4) << std::vector<unsigned char>((const unsigned char*)pszTimestamp, (const unsigned char*)pszTimestamp + strlen(pszTimestamp));
    txNew.vout[0].nValue = genesisReward;
    txNew.vout[0].scriptPubKey = genesisOutputScript;

    CBlock genesis;
    genesis.nTime    = nTime;
    genesis.nBits    = nBits;
    genesis.nNonce   = nNonce;
    genesis.nSolution = nSolution;
    genesis.nVersion = nVersion;
    genesis.vtx.push_back(txNew);
    genesis.hashPrevBlock.SetNull();
    genesis.hashMerkleRoot = BlockMerkleRoot(genesis);
    return genesis;
}

/**
 * Build the genesis block. Note that the output of its generation
 * transaction cannot be spent since it did not originally exist in the
 * database (and is in any case of zero value).
 *
 * >>> from hashlib import blake2s
 * >>> 'Zcash' + blake2s(b'The Economist 2016-10-29 Known unknown: Another crypto-currency is born. BTC#436254 0000000000000000044f321997f336d2908cf8c8d6893e88dbf067e2d949487d ETH#2521903 483039a6b6bd8bd05f0584f9a078d075e454925eb71c1f13eaff59b405a721bb DJIA close on 27 Oct 2016: 18,169.68').hexdigest()
 *
 * CBlock(hash=00040fe8, ver=4, hashPrevBlock=00000000000000, hashMerkleRoot=c4eaa5, nTime=1477641360, nBits=1f07ffff, nNonce=4695, vtx=1)
 *   CTransaction(hash=c4eaa5, ver=1, vin.size=1, vout.size=1, nLockTime=0)
 *     CTxIn(COutPoint(000000, -1), coinbase 04ffff071f0104455a6361736830623963346565663862376363343137656535303031653335303039383462366665613335363833613763616331343161303433633432303634383335643334)
 *     CTxOut(nValue=0.00000000, scriptPubKey=0x5F1DF16B2B704C8A578D0B)
 *   vMerkleTree: c4eaa5
 */
static CBlock CreateGenesisBlock(uint32_t nTime, const uint256& nNonce, const std::vector<unsigned char>& nSolution, uint32_t nBits, int32_t nVersion, const CAmount& genesisReward)
{
    const char* pszTimestamp = "Anoncoin 2026-12-04 fair launch: no premine, no dev fund, GPU mineable";
    const CScript genesisOutputScript = CScript() << ParseHex("04678afdb0fe5548271967f1a67130b7105cd6a828e03909a67962e0ea1f61deb649f6bc3f4cef38c4f35504e51ec112de5c384df7ba0b8d578a4c702b6bf11d5f") << OP_CHECKSIG;
    return CreateGenesisBlock(pszTimestamp, genesisOutputScript, nTime, nNonce, nSolution, nBits, nVersion, genesisReward);
}

#ifdef ENABLE_MINING
/**
 * Searches for a valid genesis block and prints the resulting parameters.
 *
 * A new chain cannot reuse Zcash's genesis block: its solution was produced
 * under Equihash<200,9> and is the wrong length for Anoncoin's Equihash<144,5>.
 * Run a node once per network with ANON_MINE_GENESIS=1 to produce the values,
 * then paste them into the CreateGenesisBlock call for that network.
 */
/** Read an unsigned decimal from the environment, falling back if unset or malformed. */
static uint32_t GenesisEnvU32(const char* name, uint32_t fallback)
{
    const char* v = std::getenv(name);
    if (v == nullptr || v[0] == '\0') {
        return fallback;
    }
    char* end = nullptr;
    errno = 0;
    const unsigned long parsed = std::strtoul(v, &end, 10);
    if (errno != 0 || end == v || *end != '\0' || parsed > std::numeric_limits<uint32_t>::max()) {
        printf("ignoring malformed %s=\"%s\"\n", name, v);
        return fallback;
    }
    return static_cast<uint32_t>(parsed);
}

static void MineGenesisBlock(CBlock& genesis, unsigned int n, unsigned int k, const char* network)
{
    arith_uint256 hashTarget = arith_uint256().SetCompact(genesis.nBits);

    // At the minimum difficulty only about one solution in 2^13 clears the
    // target, so this takes thousands of solver runs. Split the nonce space to
    // use more than one core: N processes with starts 0..N-1 and stride N
    // between them cover every nonce exactly once.
    const uint32_t start = GenesisEnvU32("ANON_GENESIS_NONCE_START", 0);
    const uint32_t stride = std::max<uint32_t>(1, GenesisEnvU32("ANON_GENESIS_NONCE_STRIDE", 1));
    const bool useTromp = tromp::Supports(n, k);

    printf("\n=== mining %s genesis with Equihash<%u,%u> ===\n", network, n, k);
    printf("target:   %s\n", hashTarget.GetHex().c_str());
    printf("solver:   %s\n", useTromp ? "tromp" : "portable");
    printf("nonces:   start %u, stride %u\n", start, stride);
    fflush(stdout);

    // steady_clock, not GetTimeMillis(): this runs during static
    // initialisation of the CChainParams globals, before zcashd's clock object
    // has been constructed, and calling into it here dereferences null.
    const auto began = std::chrono::steady_clock::now();
    const auto elapsedSecs = [&began]() {
        return std::chrono::duration<double>(std::chrono::steady_clock::now() - began).count();
    };
    uint64_t runs = 0;
    uint64_t solutions = 0;

    for (uint32_t nNonce = start; ; nNonce += stride) {
        genesis.nNonce = ArithToUint256(arith_uint256(nNonce));
        genesis.nSolution.clear();

        // I = the block header minus nonce and solution, exactly as the miner
        // builds it (see ZcashMiner in miner.cpp).
        eh_HashState state = EhInitialiseState(n, k);
        CEquihashInput I{genesis};
        CDataStream ss(SER_NETWORK, PROTOCOL_VERSION);
        ss << I;
        state.Update((unsigned char*)&ss[0], ss.size());

        eh_HashState curr_state = state;
        curr_state.Update(genesis.nNonce.begin(), genesis.nNonce.size());

        bool found = false;
        std::function<bool(std::vector<unsigned char>)> validBlock =
            [&genesis, &hashTarget, &found, &solutions](std::vector<unsigned char> soln) {
                solutions++;
                genesis.nSolution = soln;
                if (UintToArith256(genesis.GetHash()) > hashTarget) {
                    return false;
                }
                found = true;
                return true;
            };

        if (useTromp) {
            tromp::Solve(curr_state, validBlock);
        } else {
            EhOptimisedSolveUncancellable(n, k, curr_state, validBlock);
        }
        runs++;

        if (found) {
            printf("\n--- %s genesis found ---\n", network);
            printf("nTime     = %u\n", genesis.nTime);
            printf("nNonce    = uint256S(\"0x%s\")\n", genesis.nNonce.GetHex().c_str());
            printf("nSolution = ParseHex(\"%s\")\n", HexStr(genesis.nSolution).c_str());
            printf("hash      = uint256S(\"0x%s\")\n", genesis.GetHash().GetHex().c_str());
            printf("merkle    = uint256S(\"0x%s\")\n", genesis.hashMerkleRoot.GetHex().c_str());
            printf("found after %llu runs, %llu solutions, %.0fs\n",
                   (unsigned long long)runs, (unsigned long long)solutions, elapsedSecs());
            fflush(stdout);
            return;
        }

        if (runs % 25 == 0) {
            const double secs = std::max(1.0, elapsedSecs());
            printf("  %llu runs, %llu solutions, %.2f runs/s, at nonce %u\n",
                   (unsigned long long)runs, (unsigned long long)solutions, runs / secs, nNonce);
            fflush(stdout);
        }
    }
}

// Set ANON_MINE_GENESIS=1 to mine genesis instead of asserting against a known
// hash. Only needed once per network, when bringing the chain up.
static bool ShouldMineGenesis()
{
    const char* v = std::getenv("ANON_MINE_GENESIS");
    return v != nullptr && v[0] == '1';
}
#endif // ENABLE_MINING

/**
 * Main network
 */
/**
 * What makes a good checkpoint block?
 * + Is surrounded by blocks with reasonable timestamps
 *   (no blocks before with a timestamp after, none after with
 *    timestamp before)
 * + Contains no strange transactions
 */

const arith_uint256 maxUint = UintToArith256(uint256S("ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff"));

class CMainParams : public CChainParams {
public:
    CMainParams() {
        keyConstants.strNetworkID = "main";
        strCurrencyUnits = "ZEC";
        // Not yet registered in SLIP-0044; 0x414e is derived from "AN" and is
        // chosen to avoid colliding with Zcash's registered coin type 133.
        keyConstants.bip44CoinType = 0x414e;
        consensus.fCoinbaseMustBeShielded = true;
        // The emission schedule and the premine live in Consensus:: constants
        // (see consensus/params.h) and are shared by all three networks, so
        // there are no per-network subsidy intervals to set here.
        consensus.nMajorityEnforceBlockUpgrade = 750;
        consensus.nMajorityRejectBlockOutdated = 950;
        consensus.nMajorityWindow = 4000;
        const size_t N = 144, K = 5;
        static_assert(equihash_parameters_acceptable(N, K));
        consensus.nEquihashN = N;
        consensus.nEquihashK = K;
        // Minimum difficulty, i.e. the easiest target the retargeting algorithm
        // will ever hand out. Zcash uses 0007ffff..., which at Equihash<144,5>
        // means roughly 8192 solutions per block -- about 19 CPU-core-hours
        // here. A chain that launches with no hashrate behind it cannot move at
        // that floor, so Anoncoin uses the easiest floor the averaging window
        // permits (the assert below caps it: maxUint/powLimit must stay >=
        // nPowAveragingWindow, which rules out anything above 07ffff...).
        //
        // That puts the floor near 32 solutions per block, so a single ordinary
        // machine can keep blocks coming at launch. It is only a floor:
        // difficulty rises away from it as soon as real hashrate arrives.
        consensus.powLimit = uint256S("07ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff");
        consensus.nPowAveragingWindow = 17;
        assert(maxUint/UintToArith256(consensus.powLimit) >= consensus.nPowAveragingWindow);
        consensus.nPowMaxAdjustDown = 32; // 32% adjustment down
        consensus.nPowMaxAdjustUp = 16; // 16% adjustment up
        consensus.nPreBlossomPowTargetSpacing = Consensus::PRE_BLOSSOM_POW_TARGET_SPACING;
        consensus.nPostBlossomPowTargetSpacing = Consensus::POST_BLOSSOM_POW_TARGET_SPACING;
        consensus.nPowAllowMinDifficultyBlocksAfterHeight = std::nullopt;
        consensus.fPowNoRetargeting = false;
        consensus.vUpgrades[Consensus::BASE_SPROUT].nProtocolVersion = 170002;
        consensus.vUpgrades[Consensus::BASE_SPROUT].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_TESTDUMMY].nProtocolVersion = 170002;
        consensus.vUpgrades[Consensus::UPGRADE_TESTDUMMY].nActivationHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        // Anoncoin launches with the full modern protocol, so every upgrade is
        // active from genesis. hashActivationBlock is left unset: those were
        // Zcash's activation blocks and no equivalent history exists here.
        // nTemporaryOrchardDisablingSoftForkHeight is also left at its default
        // of NO_ACTIVATION_HEIGHT, since that soft fork was Zcash-specific.
        consensus.vUpgrades[Consensus::UPGRADE_OVERWINTER].nProtocolVersion = 170005;
        consensus.vUpgrades[Consensus::UPGRADE_OVERWINTER].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_SAPLING].nProtocolVersion = 170007;
        consensus.vUpgrades[Consensus::UPGRADE_SAPLING].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_BLOSSOM].nProtocolVersion = 170009;
        consensus.vUpgrades[Consensus::UPGRADE_BLOSSOM].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_HEARTWOOD].nProtocolVersion = 170011;
        consensus.vUpgrades[Consensus::UPGRADE_HEARTWOOD].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_CANOPY].nProtocolVersion = 170013;
        consensus.vUpgrades[Consensus::UPGRADE_CANOPY].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_NU5].nProtocolVersion = 170100;
        consensus.vUpgrades[Consensus::UPGRADE_NU5].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_NU6].nProtocolVersion = 170120;
        consensus.vUpgrades[Consensus::UPGRADE_NU6].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_NU6_1].nProtocolVersion = 170140;
        consensus.vUpgrades[Consensus::UPGRADE_NU6_1].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_NU6_2].nProtocolVersion = 170150;
        consensus.vUpgrades[Consensus::UPGRADE_NU6_2].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_ZFUTURE].nProtocolVersion = 0x7FFFFFFF;
        consensus.vUpgrades[Consensus::UPGRADE_ZFUTURE].nActivationHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;

        consensus.nFundingPeriodLength = Consensus::SUBSIDY_EPOCH_LENGTH / 48;

        // guarantees the first 2 characters, when base58 encoded, are "a1"
        keyConstants.base58Prefixes[PUBKEY_ADDRESS]     = {0x12,0x95};
        // guarantees the first 2 characters, when base58 encoded, are "a3"
        keyConstants.base58Prefixes[SCRIPT_ADDRESS]     = {0x12,0x9A};
        // the first character, when base58 encoded, is "5" or "K" or "L" (as in Bitcoin)
        keyConstants.base58Prefixes[SECRET_KEY]         = {0x80};
        // do not rely on these BIP32 prefixes; they are not specified and may change
        keyConstants.base58Prefixes[EXT_PUBLIC_KEY]     = {0x04,0x88,0xB2,0x1E};
        keyConstants.base58Prefixes[EXT_SECRET_KEY]     = {0x04,0x88,0xAD,0xE4};
        // guarantees the first 2 characters, when base58 encoded, are "zc"
        keyConstants.base58Prefixes[ZCPAYMENT_ADDRESS]  = {0x16,0x9A};
        // guarantees the first 4 characters, when base58 encoded, are "ZiVK"
        keyConstants.base58Prefixes[ZCVIEWING_KEY]      = {0xA8,0xAB,0xD3};
        // guarantees the first 2 characters, when base58 encoded, are "SK"
        keyConstants.base58Prefixes[ZCSPENDING_KEY]     = {0xAB,0x36};

        keyConstants.bech32HRPs[SAPLING_PAYMENT_ADDRESS]      = "as";
        keyConstants.bech32HRPs[SAPLING_FULL_VIEWING_KEY]     = "aviews";
        keyConstants.bech32HRPs[SAPLING_INCOMING_VIEWING_KEY] = "aivks";
        keyConstants.bech32HRPs[SAPLING_EXTENDED_SPEND_KEY]   = "anon-secret-extended-key-main";
        keyConstants.bech32HRPs[SAPLING_EXTENDED_FVK]         = "axviews";

        keyConstants.bech32mHRPs[TEX_ADDRESS]                 = "atex";
        // Anoncoin has no dev fund. Zcash's ZIP 214 funding streams, the ZIP 271
        // lockbox disbursements and the NU6 deferred lockbox are all omitted, so
        // the entire block subsidy goes to the miner.

        // The best chain should have at least this much work.
        // From block 3308324, 2026-04-15.
        // Anoncoin starts from zero work; this is raised once the chain has history.
        consensus.nMinimumChainWork = uint256S("0x00");

        /**
         * Network magic: "ANON" in ASCII. Differs from Zcash's 0x24e92764 so the
         * two networks cannot talk to each other.
         */
        pchMessageStart[0] = 0x41;
        pchMessageStart[1] = 0x4e;
        pchMessageStart[2] = 0x4f;
        pchMessageStart[3] = 0x4e;
        nDefaultPort = 9233;
        nPruneAfterHeight = 100000;

        genesis = CreateGenesisBlock(
            1477641360,
            uint256S("0x0000000000000000000000000000000000000000000000000000000000000006"),
            ParseHex("02b11077b9a1899374c5f634429af064792be8b764eb944666231fc9c2cad95108220da57e7393de6f891ab4f00902c38b9e10fa66fcf73f90fbff7633cdd2e4c51f28f28d4483b4e5d88837247a4897c21ad9c9f0fa6f351a3f3e62ce7b5b5a43fe7043"),
            0x2007ffff, 4, 0);
        bool mineGenesis = false;
#ifdef ENABLE_MINING
        mineGenesis = ShouldMineGenesis();
        if (mineGenesis) {
            MineGenesisBlock(genesis, consensus.nEquihashN, consensus.nEquihashK, "mainnet");
        }
#endif
        consensus.hashGenesisBlock = genesis.GetHash();
        if (!mineGenesis) {
            assert(consensus.hashGenesisBlock == uint256S("0x07c2bff14d7b39b18fb9cedd6dc278505f8e29fac01a0e56a2e0bf8b1fbfc976"));
            assert(genesis.hashMerkleRoot == uint256S("0xcf4419682be0d10e9b386428c8dcd1443f08cb358ba7a091db5067ff68db3a96"));
        }

        // TODO: point these at real Anoncoin seed infrastructure before launch.
        vFixedSeeds.clear();
        vSeeds.clear();

        fMiningRequiresPeers = true;
        fDefaultConsistencyChecks = false;
        fRequireStandard = true;
        fMineBlocksOnDemand = false;
        fTestnetToBeDeprecatedFieldRPC = false;

        // Anoncoin has no history to checkpoint yet; genesis only.
        checkpointData = (CCheckpointData) {
            boost::assign::map_list_of
            (      0, consensus.hashGenesisBlock),
            0,              // * UNIX timestamp of last checkpoint block
            0,              // * total number of transactions between genesis and last checkpoint
            0               // * estimated number of transactions per day after checkpoint
        };

        // Anoncoin has no Sprout history to fall back on. ZIP 209 pool-balance
        // monitoring stays enabled, but there is nothing to checkpoint.
        nSproutValuePoolCheckpointHeight = 0;
        nSproutValuePoolCheckpointBalance = 0;
        fZIP209Enabled = true;
        hashSproutValuePoolCheckpointBlock.SetNull();

        // Anoncoin starts from its own genesis, so there is no legacy block
        // index data to bootstrap and no history to checkpoint. Supply is
        // tracked from height 0.
        nChainSupplyCheckpointHeight = 0;
        nChainSupplyCheckpointTotalSupply = 0;
        nChainSupplyCheckpointTransparentValue = 0;
        nChainSupplyCheckpointSproutValue = 0;
        nChainSupplyCheckpointSaplingValue = 0;
        nChainSupplyCheckpointOrchardValue = 0;
        nChainSupplyCheckpointLockboxValue = 0;
        hashChainSupplyCheckpointBlock.SetNull();

        // Founders reward script expects a vector of 2-of-3 multisig addresses
        // Anoncoin has no founders reward, so this list is intentionally empty.
        vFoundersRewardAddress = {};

        assert(vFoundersRewardAddress.size() <= consensus.GetLastFoundersRewardBlockHeight(0));
    }
};
static CMainParams mainParams;

/**
 * Testnet (v3)
 */
class CTestNetParams : public CChainParams {
public:
    CTestNetParams() {
        keyConstants.strNetworkID = "test";
        strCurrencyUnits = "TAZ";
        keyConstants.bip44CoinType = 1;
        consensus.fCoinbaseMustBeShielded = true;
        consensus.nMajorityEnforceBlockUpgrade = 51;
        consensus.nMajorityRejectBlockOutdated = 75;
        consensus.nMajorityWindow = 400;
        const size_t N = 144, K = 5;
        static_assert(equihash_parameters_acceptable(N, K));
        consensus.nEquihashN = N;
        consensus.nEquihashK = K;
        consensus.powLimit = uint256S("07ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff");
        consensus.nPowAveragingWindow = 17;
        assert(maxUint/UintToArith256(consensus.powLimit) >= consensus.nPowAveragingWindow);
        consensus.nPowMaxAdjustDown = 32; // 32% adjustment down
        consensus.nPowMaxAdjustUp = 16; // 16% adjustment up
        consensus.nPreBlossomPowTargetSpacing = Consensus::PRE_BLOSSOM_POW_TARGET_SPACING;
        consensus.nPostBlossomPowTargetSpacing = Consensus::POST_BLOSSOM_POW_TARGET_SPACING;
        consensus.nPowAllowMinDifficultyBlocksAfterHeight = 299187;
        consensus.fPowNoRetargeting = false;
        consensus.vUpgrades[Consensus::BASE_SPROUT].nProtocolVersion = 170002;
        consensus.vUpgrades[Consensus::BASE_SPROUT].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_TESTDUMMY].nProtocolVersion = 170002;
        consensus.vUpgrades[Consensus::UPGRADE_TESTDUMMY].nActivationHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        // As on mainnet, every upgrade is active from genesis.
        consensus.vUpgrades[Consensus::UPGRADE_OVERWINTER].nProtocolVersion = 170003;
        consensus.vUpgrades[Consensus::UPGRADE_OVERWINTER].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_SAPLING].nProtocolVersion = 170007;
        consensus.vUpgrades[Consensus::UPGRADE_SAPLING].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_BLOSSOM].nProtocolVersion = 170008;
        consensus.vUpgrades[Consensus::UPGRADE_BLOSSOM].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_HEARTWOOD].nProtocolVersion = 170010;
        consensus.vUpgrades[Consensus::UPGRADE_HEARTWOOD].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_CANOPY].nProtocolVersion = 170012;
        consensus.vUpgrades[Consensus::UPGRADE_CANOPY].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_NU5].nProtocolVersion = 170050;
        consensus.vUpgrades[Consensus::UPGRADE_NU5].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_NU6].nProtocolVersion = 170110;
        consensus.vUpgrades[Consensus::UPGRADE_NU6].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_NU6_1].nProtocolVersion = 170130;
        consensus.vUpgrades[Consensus::UPGRADE_NU6_1].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_NU6_2].nProtocolVersion = 170150;
        consensus.vUpgrades[Consensus::UPGRADE_NU6_2].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_ZFUTURE].nProtocolVersion = 0x7FFFFFFF;
        consensus.vUpgrades[Consensus::UPGRADE_ZFUTURE].nActivationHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;

        consensus.nFundingPeriodLength = Consensus::SUBSIDY_EPOCH_LENGTH / 48;

        // guarantees the first 2 characters, when base58 encoded, are "am"
        keyConstants.base58Prefixes[PUBKEY_ADDRESS]     = {0x13,0x03};
        // guarantees the first 2 characters, when base58 encoded, are "a2"
        keyConstants.base58Prefixes[SCRIPT_ADDRESS]     = {0x12,0x98};
        // the first character, when base58 encoded, is "9" or "c" (as in Bitcoin)
        keyConstants.base58Prefixes[SECRET_KEY]         = {0xEF};
        // do not rely on these BIP32 prefixes; they are not specified and may change
        keyConstants.base58Prefixes[EXT_PUBLIC_KEY]     = {0x04,0x35,0x87,0xCF};
        keyConstants.base58Prefixes[EXT_SECRET_KEY]     = {0x04,0x35,0x83,0x94};
        // guarantees the first 2 characters, when base58 encoded, are "zt"
        keyConstants.base58Prefixes[ZCPAYMENT_ADDRESS]  = {0x16,0xB6};
        // guarantees the first 4 characters, when base58 encoded, are "ZiVt"
        keyConstants.base58Prefixes[ZCVIEWING_KEY]      = {0xA8,0xAC,0x0C};
        // guarantees the first 2 characters, when base58 encoded, are "ST"
        keyConstants.base58Prefixes[ZCSPENDING_KEY]     = {0xAC,0x08};

        keyConstants.bech32HRPs[SAPLING_PAYMENT_ADDRESS]      = "atestsapling";
        keyConstants.bech32HRPs[SAPLING_FULL_VIEWING_KEY]     = "aviewtestsapling";
        keyConstants.bech32HRPs[SAPLING_INCOMING_VIEWING_KEY] = "aivktestsapling";
        keyConstants.bech32HRPs[SAPLING_EXTENDED_SPEND_KEY]   = "anon-secret-extended-key-test";
        keyConstants.bech32HRPs[SAPLING_EXTENDED_FVK]         = "axviewtestsapling";

        keyConstants.bech32mHRPs[TEX_ADDRESS]                 = "atextest";

        // Testnet funding streams
        // Anoncoin testnet has no dev fund, matching mainnet.

        // On testnet we activate this rule 6 blocks after Blossom activation. From block 299188 and
        // prior to Blossom activation, the testnet minimum-difficulty threshold was 15 minutes (i.e.
        // a minimum difficulty block can be mined if no block is mined normally within 15 minutes):
        // <https://zips.z.cash/zip-0205#change-to-difficulty-adjustment-on-testnet>
        // However the median-time-past is 6 blocks behind, and the worst-case time for 7 blocks at a
        // 15-minute spacing is ~105 minutes, which exceeds the limit imposed by the soft fork of
        // 90 minutes.
        //
        // After Blossom, the minimum difficulty threshold time is changed to 6 times the block target
        // spacing, which is 7.5 minutes:
        // <https://zips.z.cash/zip-0208#minimum-difficulty-blocks-on-the-test-network>
        // 7 times that is 52.5 minutes which is well within the limit imposed by the soft fork.

        static_assert(6 * Consensus::POST_BLOSSOM_POW_TARGET_SPACING * 7 < MAX_FUTURE_BLOCK_TIME_MTP - 60,
                      "MAX_FUTURE_BLOCK_TIME_MTP is too low given block target spacing");
        consensus.nFutureTimestampSoftForkHeight = consensus.vUpgrades[Consensus::UPGRADE_BLOSSOM].nActivationHeight + 6;

        // The best chain should have at least this much work.
        consensus.nMinimumChainWork = uint256S("0x00");

        // "ANOT": Anoncoin testnet.
        pchMessageStart[0] = 0x41;
        pchMessageStart[1] = 0x4e;
        pchMessageStart[2] = 0x4f;
        pchMessageStart[3] = 0x54;
        nDefaultPort = 19233;
        nPruneAfterHeight = 1000;

        genesis = CreateGenesisBlock(
            1477648033,
            uint256S("0x000000000000000000000000000000000000000000000000000000000000000b"),
            ParseHex("0fe1b45ddc408eb08db6cd40a27c92fba0fe04b0b87d80ae1a2f1b0ae2776b19b1d28d283914e14f6c5ef58a4743e968849e105a3bf9d67e690aaeb5b26f294f98cf2c65f375eae1f5939c39327f7d3e1a6934995702ebe47054fafa024b650791f85705"),
            0x2007ffff, 4, 0);
        bool mineGenesis = false;
#ifdef ENABLE_MINING
        mineGenesis = ShouldMineGenesis();
        if (mineGenesis) {
            MineGenesisBlock(genesis, consensus.nEquihashN, consensus.nEquihashK, "testnet");
        }
#endif
        consensus.hashGenesisBlock = genesis.GetHash();
        if (!mineGenesis) {
            assert(consensus.hashGenesisBlock == uint256S("0x01efbbe1bdcbadc1df77f27b69555383eafde1af638082450b011cba437ba0c6"));
            assert(genesis.hashMerkleRoot == uint256S("0xcf4419682be0d10e9b386428c8dcd1443f08cb358ba7a091db5067ff68db3a96"));
        }

        // TODO: point these at real Anoncoin testnet seed infrastructure.
        vFixedSeeds.clear();
        vSeeds.clear();

        fMiningRequiresPeers = true;
        fDefaultConsistencyChecks = false;
        fRequireStandard = true;
        fMineBlocksOnDemand = false;
        fTestnetToBeDeprecatedFieldRPC = true;


        // Anoncoin testnet has no history to checkpoint yet; genesis only.
        checkpointData = (CCheckpointData) {
            boost::assign::map_list_of
            (0, consensus.hashGenesisBlock),
            0,           // * UNIX timestamp of last checkpoint block
            0,           // * total number of transactions between genesis and last checkpoint
            0            // * estimated number of transactions per day after checkpoint
        };

        // Anoncoin testnet has no Sprout history to fall back on.
        nSproutValuePoolCheckpointHeight = 0;
        nSproutValuePoolCheckpointBalance = 0;
        fZIP209Enabled = true;
        hashSproutValuePoolCheckpointBlock.SetNull();

        // Anoncoin testnet starts from its own genesis; supply is tracked from height 0.
        nChainSupplyCheckpointHeight = 0;
        nChainSupplyCheckpointTotalSupply = 0;
        nChainSupplyCheckpointTransparentValue = 0;
        nChainSupplyCheckpointSproutValue = 0;
        nChainSupplyCheckpointSaplingValue = 0;
        nChainSupplyCheckpointOrchardValue = 0;
        nChainSupplyCheckpointLockboxValue = 0;
        hashChainSupplyCheckpointBlock.SetNull();

        // Anoncoin has no founders reward, so this list is intentionally empty.
        vFoundersRewardAddress = {};
        assert(vFoundersRewardAddress.size() <= consensus.GetLastFoundersRewardBlockHeight(0));
    }
};
static CTestNetParams testNetParams;

/**
 * Regression test
 */
class CRegTestParams : public CChainParams {
public:
    CRegTestParams() {
        keyConstants.strNetworkID = "regtest";
        strCurrencyUnits = "REG";
        keyConstants.bip44CoinType = 1;
        consensus.fCoinbaseMustBeShielded = false;
        consensus.nMajorityEnforceBlockUpgrade = 750;
        consensus.nMajorityRejectBlockOutdated = 950;
        consensus.nMajorityWindow = 1000;
        const size_t N = 48, K = 5;
        static_assert(equihash_parameters_acceptable(N, K));
        consensus.nEquihashN = N;
        consensus.nEquihashK = K;
        consensus.powLimit = uint256S("0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f0f"); // if this is any larger, the for loop in GetNextWorkRequired can overflow bnTot
        consensus.nPowAveragingWindow = 17;
        assert(maxUint/UintToArith256(consensus.powLimit) >= consensus.nPowAveragingWindow);
        consensus.nPowMaxAdjustDown = 0; // Turn off adjustment down
        consensus.nPowMaxAdjustUp = 0; // Turn off adjustment up
        consensus.nPreBlossomPowTargetSpacing = Consensus::PRE_BLOSSOM_POW_TARGET_SPACING;
        consensus.nPostBlossomPowTargetSpacing = Consensus::POST_BLOSSOM_POW_TARGET_SPACING;
        consensus.nPowAllowMinDifficultyBlocksAfterHeight = 0;
        consensus.fPowNoRetargeting = true;
        consensus.vUpgrades[Consensus::BASE_SPROUT].nProtocolVersion = 170002;
        consensus.vUpgrades[Consensus::BASE_SPROUT].nActivationHeight =
            Consensus::NetworkUpgrade::ALWAYS_ACTIVE;
        consensus.vUpgrades[Consensus::UPGRADE_TESTDUMMY].nProtocolVersion = 170002;
        consensus.vUpgrades[Consensus::UPGRADE_TESTDUMMY].nActivationHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        consensus.vUpgrades[Consensus::UPGRADE_OVERWINTER].nProtocolVersion = 170003;
        consensus.vUpgrades[Consensus::UPGRADE_OVERWINTER].nActivationHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        consensus.vUpgrades[Consensus::UPGRADE_SAPLING].nProtocolVersion = 170006;
        consensus.vUpgrades[Consensus::UPGRADE_SAPLING].nActivationHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        consensus.vUpgrades[Consensus::UPGRADE_BLOSSOM].nProtocolVersion = 170008;
        consensus.vUpgrades[Consensus::UPGRADE_BLOSSOM].nActivationHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        consensus.vUpgrades[Consensus::UPGRADE_HEARTWOOD].nProtocolVersion = 170010;
        consensus.vUpgrades[Consensus::UPGRADE_HEARTWOOD].nActivationHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        consensus.vUpgrades[Consensus::UPGRADE_CANOPY].nProtocolVersion = 170012;
        consensus.vUpgrades[Consensus::UPGRADE_CANOPY].nActivationHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        consensus.vUpgrades[Consensus::UPGRADE_NU5].nProtocolVersion = 170050;
        consensus.vUpgrades[Consensus::UPGRADE_NU5].nActivationHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        consensus.vUpgrades[Consensus::UPGRADE_NU6].nProtocolVersion = 170110;
        consensus.vUpgrades[Consensus::UPGRADE_NU6].nActivationHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        consensus.vUpgrades[Consensus::UPGRADE_NU6_1].nProtocolVersion = 170130;
        consensus.vUpgrades[Consensus::UPGRADE_NU6_1].nActivationHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        consensus.nTemporaryOrchardDisablingSoftForkHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        consensus.vUpgrades[Consensus::UPGRADE_NU6_2].nProtocolVersion = 170150;
        consensus.vUpgrades[Consensus::UPGRADE_NU6_2].nActivationHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;
        consensus.vUpgrades[Consensus::UPGRADE_ZFUTURE].nProtocolVersion = 0x7FFFFFFF;
        consensus.vUpgrades[Consensus::UPGRADE_ZFUTURE].nActivationHeight =
            Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;

        consensus.nFundingPeriodLength = Consensus::SUBSIDY_EPOCH_LENGTH / 48;
        // Defined funding streams can be enabled with node config flags.

        // These prefixes are the same as the testnet prefixes
        keyConstants.base58Prefixes[PUBKEY_ADDRESS]     = {0x13,0x03};
        keyConstants.base58Prefixes[SCRIPT_ADDRESS]     = {0x12,0x98};
        keyConstants.base58Prefixes[SECRET_KEY]         = {0xEF};
        // do not rely on these BIP32 prefixes; they are not specified and may change
        keyConstants.base58Prefixes[EXT_PUBLIC_KEY]     = {0x04,0x35,0x87,0xCF};
        keyConstants.base58Prefixes[EXT_SECRET_KEY]     = {0x04,0x35,0x83,0x94};
        keyConstants.base58Prefixes[ZCPAYMENT_ADDRESS]  = {0x16,0xB6};
        keyConstants.base58Prefixes[ZCVIEWING_KEY]      = {0xA8,0xAC,0x0C};
        keyConstants.base58Prefixes[ZCSPENDING_KEY]     = {0xAC,0x08};

        keyConstants.bech32HRPs[SAPLING_PAYMENT_ADDRESS]      = "aregtestsapling";
        keyConstants.bech32HRPs[SAPLING_FULL_VIEWING_KEY]     = "aviewregtestsapling";
        keyConstants.bech32HRPs[SAPLING_INCOMING_VIEWING_KEY] = "aivkregtestsapling";
        keyConstants.bech32HRPs[SAPLING_EXTENDED_SPEND_KEY]   = "anon-secret-extended-key-regtest";
        keyConstants.bech32HRPs[SAPLING_EXTENDED_FVK]         = "axviewregtestsapling";

        keyConstants.bech32mHRPs[TEX_ADDRESS]                 = "atexregtest";

        // The best chain should have at least this much work.
        consensus.nMinimumChainWork = uint256S("0x00");

        // "ANOR": Anoncoin regtest.
        pchMessageStart[0] = 0x41;
        pchMessageStart[1] = 0x4e;
        pchMessageStart[2] = 0x4f;
        pchMessageStart[3] = 0x52;
        nDefaultPort = 19344;
        nPruneAfterHeight = 1000;

        genesis = CreateGenesisBlock(
            1296688602,
            uint256S("0x0000000000000000000000000000000000000000000000000000000000000033"),
            ParseHex("00a6993bb19eaef3c5120bcce91615aed18502e50b9cf80e86372d0778caf25396a1efac"),
            0x200f0f0f, 4, 0);
        bool mineGenesis = false;
#ifdef ENABLE_MINING
        mineGenesis = ShouldMineGenesis();
        if (mineGenesis) {
            MineGenesisBlock(genesis, consensus.nEquihashN, consensus.nEquihashK, "regtest");
        }
#endif
        consensus.hashGenesisBlock = genesis.GetHash();
        if (!mineGenesis) {
            assert(consensus.hashGenesisBlock == uint256S("0x0d2349164a165e44dd6287256a2105a54892a4d0f4e134da6fd6fe085384bff3"));
            assert(genesis.hashMerkleRoot == uint256S("0xcf4419682be0d10e9b386428c8dcd1443f08cb358ba7a091db5067ff68db3a96"));
        }

        vFixedSeeds.clear(); //!< Regtest mode doesn't have any fixed seeds.
        vSeeds.clear();      //!< Regtest mode doesn't have any DNS seeds.

        fMiningRequiresPeers = false;
        fDefaultConsistencyChecks = true;
        fRequireStandard = false;
        fMineBlocksOnDemand = true;
        fTestnetToBeDeprecatedFieldRPC = false;

        checkpointData = (CCheckpointData){
            boost::assign::map_list_of
            ( 0, uint256S("0f9188f13cb7b2c71f2a335e3a4fc328bf5beb436012afca590b1a11466e2206")),
            0,
            0,
            0
        };

        // Founders reward script expects a vector of 2-of-3 multisig addresses
        // Anoncoin has no founders reward, so this list is intentionally empty.
        vFoundersRewardAddress = {};
        assert(vFoundersRewardAddress.size() <= consensus.GetLastFoundersRewardBlockHeight(0));

        // do not require the wallet backup to be confirmed in regtest mode
        fRequireWalletBackup = false;
    }

    void UpdateNetworkUpgradeParameters(Consensus::UpgradeIndex idx, int nActivationHeight)
    {
        assert(idx > Consensus::BASE_SPROUT && idx < Consensus::MAX_NETWORK_UPGRADES);
        consensus.vUpgrades[idx].nActivationHeight = nActivationHeight;
    }

    void UpdateFundingStreamParameters(Consensus::FundingStreamIndex idx, Consensus::FundingStream fs)
    {
        assert(idx >= Consensus::FIRST_FUNDING_STREAM && idx < Consensus::MAX_FUNDING_STREAMS);
        consensus.vFundingStreams[idx] = fs;
    }

    void UpdateOnetimeLockboxDisbursementParameters(
        Consensus::OnetimeLockboxDisbursementIndex idx,
        Consensus::OnetimeLockboxDisbursement ld)
    {
        assert(idx >= Consensus::FIRST_ONETIME_LOCKBOX_DISBURSEMENT && idx < Consensus::MAX_ONETIME_LOCKBOX_DISBURSEMENTS);
        consensus.vOnetimeLockboxDisbursements[idx] = ld;
    }

    void UpdateRegtestPow(
        int64_t nPowMaxAdjustDown,
        int64_t nPowMaxAdjustUp,
        uint256 powLimit,
        bool noRetargeting)
    {
        consensus.nPowMaxAdjustDown = nPowMaxAdjustDown;
        consensus.nPowMaxAdjustUp = nPowMaxAdjustUp;
        consensus.powLimit = powLimit;
        consensus.fPowNoRetargeting = noRetargeting;
    }

    void UpdateTemporaryOrchardDisablingSoftForkHeight(int nHeight)
    {
        consensus.nTemporaryOrchardDisablingSoftForkHeight = nHeight;
    }

    void SetRegTestZIP209Enabled() {
        fZIP209Enabled = true;
    }

    void SetRegTestAllowLegacyChainSupplyData() {
        fRegTestAllowLegacyChainSupplyData = true;
    }

    void SetRegTestChainSupplyCheckpoint() {
        // Hardcoded checkpoint at height 200 (the tip of the regtest caches).
        // The block hash is left null; FallbackChainSupplyCheckpoint
        // skips the hash check when it is null.
        // Values from the sprout regtest cache at height 200.
        // The sprout cache has 4 × 50 ZEC = 200 ZEC shielded into Sprout.
        nChainSupplyCheckpointHeight = 200;
        nChainSupplyCheckpointTotalSupply = 214375000000;
        nChainSupplyCheckpointTransparentValue = 194375000000;
        nChainSupplyCheckpointSproutValue = 20000000000;
        nChainSupplyCheckpointSaplingValue = 0;
        nChainSupplyCheckpointOrchardValue = 0;
        nChainSupplyCheckpointLockboxValue = 0;
        hashChainSupplyCheckpointBlock.SetNull();
    }
};
static CRegTestParams regTestParams;

static const CChainParams* pCurrentParams = nullptr;

const CChainParams& Params() {
    assert(pCurrentParams);
    return *pCurrentParams;
}

const CChainParams& Params(const std::string& chain)
{
    if (chain == CBaseChainParams::MAIN)
            return mainParams;
    else if (chain == CBaseChainParams::TESTNET)
            return testNetParams;
    else if (chain == CBaseChainParams::REGTEST)
            return regTestParams;
    else
        throw std::runtime_error(strprintf("%s: Unknown chain %s.", __func__, chain));
}

void SelectParams(const std::string& network)
{
    SelectBaseParams(network);
    pCurrentParams = &Params(network);

    // Some python qa rpc tests need to enforce the coinbase consensus rule
    if (network == CBaseChainParams::REGTEST && mapArgs.count("-regtestshieldcoinbase")) {
        regTestParams.SetRegTestCoinbaseMustBeShielded();
    }

    // When a developer is debugging turnstile violations in regtest mode, enable ZIP209
    if (network == CBaseChainParams::REGTEST && mapArgs.count("-developersetpoolsizezero")) {
        regTestParams.SetRegTestZIP209Enabled();
    }

    // Allow regtest tests that use legacy block index data (lacking nChainSupplyDelta)
    // to skip the supply consistency check rather than aborting the node.
    if (network == CBaseChainParams::REGTEST && mapArgs.count("-regtestallowlegacychainsupplydata")) {
        regTestParams.SetRegTestAllowLegacyChainSupplyData();
    }

    if (network == CBaseChainParams::REGTEST && mapArgs.count("-regtestchainsupplycheckpoint")) {
        regTestParams.SetRegTestChainSupplyCheckpoint();
    }

    // Enable ZIP 209 enforcement without zeroing shielded pool balances.
    if (network == CBaseChainParams::REGTEST && mapArgs.count("-regtestenablezip209")) {
        regTestParams.SetRegTestZIP209Enabled();
    }
}


// Block height must be >0 and <=last founders reward block height
// Index variable i ranges from 0 - (vFoundersRewardAddress.size()-1)
std::string CChainParams::GetFoundersRewardAddressAtHeight(int nHeight) const {
    // Anoncoin has no founders reward, so vFoundersRewardAddress is always
    // empty and every caller's height guard is false. Bail out explicitly
    // rather than dividing by its size below, since the asserts that would
    // otherwise catch this are compiled out under NDEBUG.
    if (vFoundersRewardAddress.empty()) {
        throw std::runtime_error("Anoncoin has no founders reward addresses");
    }
    int preBlossomMaxHeight = consensus.GetLastFoundersRewardBlockHeight(0);
    // zip208
    // FounderAddressAdjustedHeight(height) :=
    // height, if not IsBlossomActivated(height)
    // BlossomActivationHeight + floor((height - BlossomActivationHeight) / BlossomPoWTargetSpacingRatio), otherwise
    bool blossomActive = consensus.NetworkUpgradeActive(nHeight, Consensus::UPGRADE_BLOSSOM);
    if (blossomActive) {
        int blossomActivationHeight = consensus.vUpgrades[Consensus::UPGRADE_BLOSSOM].nActivationHeight;
        nHeight = blossomActivationHeight + ((nHeight - blossomActivationHeight) / Consensus::BLOSSOM_POW_TARGET_SPACING_RATIO);
    }
    assert(nHeight > 0 && nHeight <= preBlossomMaxHeight);
    size_t addressChangeInterval = (preBlossomMaxHeight + vFoundersRewardAddress.size()) / vFoundersRewardAddress.size();
    size_t i = nHeight / addressChangeInterval;
    return vFoundersRewardAddress[i];
}

// Block height must be >0 and <=last founders reward block height
// The founders reward address is expected to be a multisig (P2SH) address
CScript CChainParams::GetFoundersRewardScriptAtHeight(int nHeight) const {
    assert(nHeight > 0 && nHeight <= consensus.GetLastFoundersRewardBlockHeight(nHeight));

    KeyIO keyIO(*this);
    auto address = keyIO.DecodePaymentAddress(GetFoundersRewardAddressAtHeight(nHeight).c_str());
    assert(address.has_value());
    assert(std::holds_alternative<CScriptID>(address.value()));
    CScriptID scriptID = std::get<CScriptID>(address.value());
    CScript script = CScript() << OP_HASH160 << ToByteVector(scriptID) << OP_EQUAL;
    return script;
}

std::string CChainParams::GetFoundersRewardAddressAtIndex(int i) const {
    assert(i >= 0 && i < vFoundersRewardAddress.size());
    return vFoundersRewardAddress[i];
}

CScript CChainParams::GetPremineScript() const {
    // Decoded with the mainnet key constants on every network, not with this
    // network's own, so that mainnet, testnet and regtest all enforce the
    // identical premine script. Consensus::PREMINE_ADDRESS is a single
    // mainnet-encoded "a1" address; there is deliberately no per-network
    // variant to keep the patch point to one constant.
    //
    // Decoding happens lazily, never during static initialisation of the
    // CChainParams globals.
    KeyIO keyIO(mainParams);
    auto address = keyIO.DecodePaymentAddress(Consensus::PREMINE_ADDRESS);
    if (!address.has_value() || !std::holds_alternative<CKeyID>(address.value())) {
        throw std::runtime_error(
            "Consensus::PREMINE_ADDRESS is not a valid Anoncoin transparent P2PKH address");
    }
    CScript script = GetScriptForDestination(std::get<CKeyID>(address.value()));

    // A mistyped address that still decodes would silently redirect a billion
    // ANON, and base58check would not catch a transposition that happens to
    // produce a valid checksum. Pin the resulting script to the hash that was
    // derived independently from the premine key's pubkey.
    if (HexStr(script) != Consensus::PREMINE_SCRIPT_HEX) {
        throw std::runtime_error(
            "The premine script derived from Consensus::PREMINE_ADDRESS does not match "
            "Consensus::PREMINE_SCRIPT_HEX; one of the two was edited without the other");
    }
    return script;
}

void UpdateNetworkUpgradeParameters(Consensus::UpgradeIndex idx, int nActivationHeight)
{
    regTestParams.UpdateNetworkUpgradeParameters(idx, nActivationHeight);
}

void UpdateFundingStreamParameters(Consensus::FundingStreamIndex idx, Consensus::FundingStream fs)
{
    regTestParams.UpdateFundingStreamParameters(idx, fs);
}

void UpdateOnetimeLockboxDisbursementParameters(
    Consensus::OnetimeLockboxDisbursementIndex idx,
    Consensus::OnetimeLockboxDisbursement ld)
{
    regTestParams.UpdateOnetimeLockboxDisbursementParameters(idx, ld);
}

void UpdateRegtestPow(
    int64_t nPowMaxAdjustDown,
    int64_t nPowMaxAdjustUp,
    uint256 powLimit,
    bool noRetargeting)
{
    regTestParams.UpdateRegtestPow(nPowMaxAdjustDown, nPowMaxAdjustUp, powLimit, noRetargeting);
}

void UpdateRegtestTemporaryOrchardDisablingSoftForkHeight(int nHeight)
{
    regTestParams.UpdateTemporaryOrchardDisablingSoftForkHeight(nHeight);
}

// Copyright (c) 2009-2010 Satoshi Nakamoto
// Copyright (c) 2009-2014 The Bitcoin Core developers
// Copyright (c) 2016-2023 The Zcash developers
// Distributed under the MIT software license, see the accompanying
// file COPYING or https://www.opensource.org/licenses/mit-license.php .

#ifndef BITCOIN_CONSENSUS_PARAMS_H
#define BITCOIN_CONSENSUS_PARAMS_H

#include <script/script.h>
#include <amount.h>
#include <consensus/funding.h>
#include "uint256.h"
#include "key_constants.h"
#include <zcash/address/sapling.hpp>

#include <optional>
#include <variant>

namespace Consensus {

// Early declaration to ensure it is accessible.
struct Params;

/**
 * Index into Params.vUpgrades and NetworkUpgradeInfo
 *
 * Being array indices, these MUST be numbered consecutively.
 *
 * The order of these indices MUST match the order of the upgrades on-chain, as
 * several functions depend on the enum being sorted.
 */
enum UpgradeIndex : uint32_t {
    // Sprout must be first
    BASE_SPROUT,
    UPGRADE_TESTDUMMY,
    UPGRADE_OVERWINTER,
    UPGRADE_SAPLING,
    UPGRADE_BLOSSOM,
    UPGRADE_HEARTWOOD,
    UPGRADE_CANOPY,
    UPGRADE_NU5,
    UPGRADE_NU6,
    UPGRADE_NU6_1,
    UPGRADE_NU6_2,
    // Add new network upgrades before this line.
    // NOTE: Also add new upgrades to NetworkUpgradeInfo in upgrades.cpp
    UPGRADE_ZFUTURE,
    MAX_NETWORK_UPGRADES
};

struct NetworkUpgrade {
    /**
     * The first protocol version which will understand the new consensus rules
     */
    int nProtocolVersion;

    /**
     * Height of the first block for which the new consensus rules will be active
     */
    int nActivationHeight;

    /**
     * Special value for nActivationHeight indicating that the upgrade is always active.
     * This is useful for testing, as it means tests don't need to deal with the activation
     * process (namely, faking a chain of somewhat-arbitrary length).
     *
     * New blockchains that want to enable upgrade rules from the beginning can also use
     * this value. However, additional care must be taken to ensure the genesis block
     * satisfies the enabled rules.
     */
    static constexpr int ALWAYS_ACTIVE = 0;

    /**
     * Special value for nActivationHeight indicating that the upgrade will never activate.
     * This is useful when adding upgrade code that has a testnet activation height, but
     * should remain disabled on mainnet.
     */
    static constexpr int NO_ACTIVATION_HEIGHT = -1;

    /**
     * The hash of the block at height nActivationHeight, if known. This is set manually
     * after a network upgrade activates.
     *
     * We use this in IsInitialBlockDownload to detect whether we are potentially being
     * fed a fake alternate chain. We use NU activation blocks for this purpose instead of
     * the checkpoint blocks, because network upgrades (should) have significantly more
     * scrutiny than regular releases. nMinimumChainWork MUST be set to at least the chain
     * work of this block, otherwise this detection will have false positives.
     */
    std::optional<uint256> hashActivationBlock;
};

/**
 * Type for the development funding lockbox(es). At present there is only one; this is
 * not implemented as a singleton because it needs to be copyable so long as the
 * `FundingStream` type is so.
 */
class Lockbox
{
public:
    Lockbox() {}

    // At present there is only a single lockbox.
    friend bool operator==(const Lockbox& lhs, const Lockbox& rhs)
    {
        return true;
    }

    friend bool operator<(const Lockbox& lhs, const Lockbox& rhs)
    {
        return false;
    }
};

typedef std::variant<libzcash::SaplingPaymentAddress, CScript, Lockbox> FundingStreamRecipient;
typedef std::pair<FundingStreamRecipient, CAmount> FundingStreamElement;

/**
 * Index into Params.vFundingStreams.
 *
 * Being array indices, these MUST be numbered consecutively.
 */
enum FundingStreamIndex : uint32_t {
    FS_ZIP214_BP,
    FS_ZIP214_ZF,
    FS_ZIP214_MG,
    FS_FPF_ZCG,
    FS_DEFERRED,
    FS_FPF_ZCG_H3,
    FS_CCF_H3,
    MAX_FUNDING_STREAMS,
};
const auto FIRST_FUNDING_STREAM = FS_ZIP214_BP;

extern const struct FSInfo FundingStreamInfo[];

enum FundingStreamError {
    CANOPY_NOT_ACTIVE,
    ILLEGAL_RANGE,
    INSUFFICIENT_RECIPIENTS,
    NU6_NOT_ACTIVE,
};

class FundingStream
{
private:
    int startHeight;
    int endHeight;
    std::vector<FundingStreamRecipient> recipients;

    FundingStream(int startHeight, int endHeight, const std::vector<FundingStreamRecipient>& recipients):
        startHeight(startHeight), endHeight(endHeight), recipients(recipients) { }
public:
    FundingStream(const FundingStream& fs):
        startHeight(fs.startHeight), endHeight(fs.endHeight), recipients(fs.recipients) { }

    static std::variant<FundingStream, FundingStreamError> ValidateFundingStream(
        const Consensus::Params& params,
        const int startHeight,
        const int endHeight,
        const std::vector<FundingStreamRecipient>& recipients
    );

    static FundingStream ParseFundingStream(
        const Consensus::Params& params,
        const KeyConstants& keyConstants,
        const int startHeight,
        const int endHeight,
        const std::vector<std::string>& strAddresses,
        const bool allowDeferredPool);

    int GetStartHeight() const { return startHeight; };
    int GetEndHeight() const { return endHeight; };
    const std::vector<FundingStreamRecipient>& GetRecipients() const {
        return recipients;
    };

    FundingStreamRecipient Recipient(const Params& params, int nHeight) const;
};

/**
 * Index into Params.vOnetimeLockboxDisbursements.
 *
 * Being array indices, these MUST be numbered consecutively.
 */
enum OnetimeLockboxDisbursementIndex : uint32_t {
    LD_ZIP271_NU6_1_CHUNK_1,
    LD_ZIP271_NU6_1_CHUNK_2,
    LD_ZIP271_NU6_1_CHUNK_3,
    LD_ZIP271_NU6_1_CHUNK_4,
    LD_ZIP271_NU6_1_CHUNK_5,
    LD_ZIP271_NU6_1_CHUNK_6,
    LD_ZIP271_NU6_1_CHUNK_7,
    LD_ZIP271_NU6_1_CHUNK_8,
    LD_ZIP271_NU6_1_CHUNK_9,
    LD_ZIP271_NU6_1_CHUNK_10,
    MAX_ONETIME_LOCKBOX_DISBURSEMENTS
};
const auto FIRST_ONETIME_LOCKBOX_DISBURSEMENT = LD_ZIP271_NU6_1_CHUNK_1;

/**
 * An amount of funds that the activation block for the given upgrade must
 * disburse from the lockbox to the given recipient.
 */
class OnetimeLockboxDisbursement
{
private:
    UpgradeIndex upgrade;
    CAmount zatoshis;
    CScript recipient;

    OnetimeLockboxDisbursement(UpgradeIndex upgrade, CAmount zatoshis, CScript& recipient):
        upgrade(upgrade), zatoshis(zatoshis), recipient(recipient) { }
public:
    OnetimeLockboxDisbursement(const OnetimeLockboxDisbursement& fs):
        upgrade(fs.upgrade), zatoshis(fs.zatoshis), recipient(fs.recipient) { }

    static OnetimeLockboxDisbursement Parse(
        const Consensus::Params& params,
        const KeyConstants& keyConstants,
        const UpgradeIndex upgrade,
        const CAmount zatoshis,
        const std::string& strAddress);

    UpgradeIndex GetUpgrade() const { return upgrade; };
    CAmount GetAmount() const { return zatoshis; };
    CScript GetRecipient() const { return recipient; };
};

enum ConsensusFeature : uint32_t {
    // Index value for the maximum consensus feature ID.
    MAX_FEATURES
};
const auto FIRST_CONSENSUS_FEATURE = MAX_FEATURES;

template <class Feature>
struct FeatureInfo {
    std::vector<Feature> dependsOn;
    UpgradeIndex activation;
};

/**
 * A FeatureSet encodes a directed acyclic graph of feature dependencies
 * as an array indexed by feature ID. Values are FeatureInfo objects
 * containing the list of feature IDs upon which the index's feature ID
 * depends.
 *
 * The `Feature` and `Params` template parameters permit for the
 * logic of `FeatureActive` to be tested against a mock set of
 * features and activation heights.
 */
template <class Feature, class Params>
class FeatureSet {
private:
    std::vector<FeatureInfo<Feature>> features;
public:
    FeatureSet(std::vector<FeatureInfo<Feature>> features): features(features) {
    }

    bool FeatureActive(
            const Params& params,
            const int nHeight,
            const Feature feature) const {
        assert(feature < features.size());

        // The feature must be explicitly required by a CLI argument or by
        // the feature being universally available above a network upgrade
        // activation height.
        if (params.NetworkUpgradeActive(nHeight, features[feature].activation) ||
                params.FeatureRequired(feature)) {
            // Transitively check that if a feature is active, all of the other features
            // that it depends on are also active.
            auto requires = features[feature].dependsOn;
            assert(std::all_of(
                requires.begin(),
                requires.end(),
                [&](Feature feat) {
                    return FeatureActive(params, nHeight, feat);
                }
            ));

            return true;
        } else {
            return false;
        }
    }
};

/**
 * The set of features supported by Zcashd.
 */
const FeatureSet<ConsensusFeature, Params> Features({});

/** ZIP208 block target interval in seconds. */
static const unsigned int PRE_BLOSSOM_POW_TARGET_SPACING = 150;
static const unsigned int POST_BLOSSOM_POW_TARGET_SPACING = 75;
static_assert(PRE_BLOSSOM_POW_TARGET_SPACING > POST_BLOSSOM_POW_TARGET_SPACING, "Blossom target spacing must be less than pre-Blossom target spacing.");
static_assert(PRE_BLOSSOM_POW_TARGET_SPACING % POST_BLOSSOM_POW_TARGET_SPACING == 0, "Blossom target spacing must exactly divide pre-Blossom target spacing.");

static const int BLOSSOM_POW_TARGET_SPACING_RATIO = PRE_BLOSSOM_POW_TARGET_SPACING / POST_BLOSSOM_POW_TARGET_SPACING;
static_assert(BLOSSOM_POW_TARGET_SPACING_RATIO * POST_BLOSSOM_POW_TARGET_SPACING == PRE_BLOSSOM_POW_TARGET_SPACING, "Invalid BLOSSOM_POW_TARGET_SPACING_RATIO");

/**
 * ===========================================================================
 * ANONCOIN EMISSION SCHEDULE
 * ===========================================================================
 *
 * A Dogecoin-style front-loaded curve: the subsidy halves five times over the
 * first year and then pays a flat tail for ever. There is no slow start and
 * there are no halvings after the fifth.
 *
 *   epoch  height range        reward per block
 *   1      0       - 83,999      250,000 ANON
 *   2      84,000  - 167,999     125,000 ANON
 *   3      168,000 - 251,999      62,500 ANON
 *   4      252,000 - 335,999      31,250 ANON
 *   5      336,000 - 419,999      15,625 ANON
 *   tail   420,000 and after      10,000 ANON  (for ever, no further halving)
 *
 * At the 75s post-Blossom spacing that Anoncoin uses from genesis, one epoch
 * is 84,000 * 75s = 72.9 days, so the five epochs finish 364.6 days after
 * launch. Only SUBSIDY_EPOCH_LENGTH is chosen; everything else derives from
 * it. The tail is deliberately NOT the sixth halving (which would be 7,812.5
 * ANON): it is a floor, and it never decays, which is why MAX_MONEY in
 * amount.h is a representability limit rather than a convergent cap.
 *
 * The epoch schedule is a property of Anoncoin, not of a particular network,
 * so all three networks share it rather than carrying per-network intervals.
 */
static const int SUBSIDY_EPOCH_LENGTH = 84000;
/** Number of halvings before the flat tail begins. */
static const int SUBSIDY_EPOCH_COUNT = 5;
/** Reward paid by epoch 1, before any halving. */
static const CAmount INITIAL_BLOCK_SUBSIDY = 250000 * COIN;
/** The perpetual tail reward paid from SUBSIDY_TAIL_HEIGHT onwards. */
static const CAmount TAIL_BLOCK_SUBSIDY = 10000 * COIN;
/** First height of the flat tail: 84,000 * 5 = 420,000. */
static const int SUBSIDY_TAIL_HEIGHT = SUBSIDY_EPOCH_LENGTH * SUBSIDY_EPOCH_COUNT;

/** Reward paid by the last halving epoch, i.e. epoch SUBSIDY_EPOCH_COUNT. */
static const CAmount FINAL_EPOCH_SUBSIDY = INITIAL_BLOCK_SUBSIDY >> (SUBSIDY_EPOCH_COUNT - 1);
static_assert(FINAL_EPOCH_SUBSIDY << (SUBSIDY_EPOCH_COUNT - 1) == INITIAL_BLOCK_SUBSIDY,
    "INITIAL_BLOCK_SUBSIDY must halve SUBSIDY_EPOCH_COUNT-1 times without truncation");
static_assert(TAIL_BLOCK_SUBSIDY > 0 && TAIL_BLOCK_SUBSIDY < FINAL_EPOCH_SUBSIDY,
    "the tail must be a positive floor below the final epoch's reward");
static_assert(INITIAL_BLOCK_SUBSIDY <= MAX_MONEY, "a single block's subsidy must be a valid amount");

/**
 * ===========================================================================
 * ANONCOIN PREMINE
 * ===========================================================================
 *
 * The block at PREMINE_HEIGHT must pay PREMINE_AMOUNT to PREMINE_ADDRESS, in
 * addition to that block's ordinary subsidy, or the block is invalid. This is
 * a consensus rule enforced in ContextualCheckBlock, built the way Zcash's
 * founders reward was: the miner cannot skip it or redirect it.
 *
 * Block 1's coinbase therefore totals PREMINE_AMOUNT + 250,000 ANON
 * = 1,000,250,000 ANON.
 */
/**
 * The premine destination. Generated 2026-12-04 on a throwaway, peerless
 * zcashd instance; the key was exported and the server-side copy shredded, so
 * the only copy lives offline. Its P2PKH script is
 * 76a914f8879b91cc1802a5f7db7b033c80052f12ae272e88ac, i.e. HASH160
 * f8879b91cc1802a5f7db7b033c80052f12ae272e, verified by recomputing
 * RIPEMD160(SHA256(pubkey)) independently of the address encoding.
 */
static const char* const PREMINE_ADDRESS = "a1WTSvK6kjco92Hvm1E2VuGzQkFx3iAD4oS";
/**
 * The P2PKH script PREMINE_ADDRESS must produce. Cross-checked against the
 * address in CChainParams::GetPremineScript so that editing one without the
 * other, or mistyping the address into something that still decodes, aborts
 * instead of quietly paying the premine somewhere else.
 */
static const char* const PREMINE_SCRIPT_HEX =
    "76a914f8879b91cc1802a5f7db7b033c80052f12ae272e88ac";
/** Total premine, paid in full at PREMINE_HEIGHT. */
static const CAmount PREMINE_AMOUNT = 1000000000LL * COIN;
/** The premine is paid by the block at this height, i.e. the first mined block. */
static const int PREMINE_HEIGHT = 1;

/**
 * Largest value a single transparent output may carry.
 *
 * This is not a zcashd limit: it is librustzcash's. Every CTransaction is
 * reparsed through `zcash_transaction_digests` on construction (see
 * CTransaction::UpdateHash), and `zcash_transparent`'s TxOut::read builds a
 * `Zatoshis`, which rejects anything above zcash_protocol's own MAX_MONEY of
 * 21,000,000 * COIN. A transaction with a larger output cannot be
 * deserialized at all, so the premine cannot be paid as one output.
 */
static const CAmount MAX_TRANSPARENT_OUTPUT = 21000000LL * COIN;

/**
 * The premine is therefore split across PREMINE_OUTPUT_COUNT equal outputs,
 * all paying PREMINE_ADDRESS, in the same coinbase. Consensus checks the
 * total paid to the premine script, not the shape of the split.
 */
static const int PREMINE_OUTPUT_COUNT = 50;
static const CAmount PREMINE_OUTPUT_AMOUNT = PREMINE_AMOUNT / PREMINE_OUTPUT_COUNT;
static_assert(PREMINE_OUTPUT_AMOUNT * PREMINE_OUTPUT_COUNT == PREMINE_AMOUNT,
    "PREMINE_OUTPUT_COUNT must divide PREMINE_AMOUNT exactly");
static_assert(PREMINE_OUTPUT_AMOUNT <= MAX_TRANSPARENT_OUTPUT,
    "each premine output must be representable by librustzcash; raise PREMINE_OUTPUT_COUNT");
static_assert(PREMINE_AMOUNT + INITIAL_BLOCK_SUBSIDY <= MAX_MONEY,
    "block 1's coinbase must be a valid amount");

/**
 * Parameters that influence chain consensus.
 */
struct Params {
    /**
     * Returns the activation height for the specified network upgrade, if any.
     */
    std::optional<int> GetActivationHeight(Consensus::UpgradeIndex idx) const;

    /**
     * Returns true if the given network upgrade is active as of the given block
     * height. Caller must check that the height is >= 0 (and handle unknown
     * heights).
     */
    bool NetworkUpgradeActive(int nHeight, Consensus::UpgradeIndex idx) const;

    /**
     * Returns the activation height of the latest settled upgrade, as defined
     * in <https://zips.z.cash/protocol/protocol.pdf#blockchain>.
     */
    int HeightOfLatestSettledUpgrade() const;

    bool FutureTimestampSoftForkActive(int nHeight) const;

    bool TemporaryOrchardDisablingSoftForkActive(int nHeight) const;

    bool FeatureActive(int nHeight, Consensus::ConsensusFeature feature) const;

    bool FeatureRequired(Consensus::ConsensusFeature feature) const;

    uint256 hashGenesisBlock;

    bool fCoinbaseMustBeShielded = false;

    /**
     * Identify the halving index at the specified height: 0 during epoch 1,
     * rising by one each SUBSIDY_EPOCH_LENGTH blocks and saturating at
     * SUBSIDY_EPOCH_COUNT once the flat tail begins. Anoncoin has no slow
     * start, so the result is never negative.
     *
     * Note that index SUBSIDY_EPOCH_COUNT is not a halving: it marks the tail,
     * whose reward is a fixed floor rather than INITIAL_BLOCK_SUBSIDY halved
     * again. Do not use this to compute a subsidy; call GetBlockSubsidy.
     */
    int Halving(int nHeight) const;

    /**
     * Get the block height of the specified halving.
     */
    int HalvingHeight(int nHeight, int halvingIndex) const;

    int GetLastFoundersRewardBlockHeight(int nHeight) const;

    int FundingPeriodIndex(int fundingStreamStartHeight, int nHeight) const;

    /** Used to check majorities for block version upgrade */
    int nMajorityEnforceBlockUpgrade;
    int nMajorityRejectBlockOutdated;
    int nMajorityWindow;
    NetworkUpgrade vUpgrades[MAX_NETWORK_UPGRADES];

    int nFundingPeriodLength;
    std::optional<FundingStream> vFundingStreams[MAX_FUNDING_STREAMS];
    void AddZIP207FundingStream(
        const KeyConstants& keyConstants,
        FundingStreamIndex idx,
        int startHeight,
        int endHeight,
        const std::vector<std::string>& addresses);

    void AddZIP207LockboxStream(
        const KeyConstants& keyConstants,
        FundingStreamIndex idx,
        int startHeight,
        int endHeight);

    std::optional<OnetimeLockboxDisbursement> vOnetimeLockboxDisbursements[MAX_ONETIME_LOCKBOX_DISBURSEMENTS];

    /**
     * Defines a one-time lockbox disbursement for this network.
     *
     * The disbursement amounts are hard-coded, instead of being calculated as the amount
     * in the lockbox at the upgrade activation. `nChainLockboxValue` tracks the latter,
     * but we only know it once we've received all of a block's ancestors, which would be
     * too late in the consensus rules. We need to be able to calculate `lockboxValue` in
     * `SetChainPoolValues`, at which point we only know the block's height and contents.
     */
    void AddZIP271LockboxDisbursement(
        const KeyConstants& keyConstants,
        OnetimeLockboxDisbursementIndex idx,
        UpgradeIndex upgrade,
        CAmount zatoshis,
        const std::string& strAddress);

    /**
     * Returns the total block subsidy as of the given block height
     */
    CAmount GetBlockSubsidy(int nHeight) const;

    /**
     * Returns the mandatory premine amount payable by the block at the given
     * height: PREMINE_AMOUNT at PREMINE_HEIGHT and zero everywhere else.
     *
     * This is paid in addition to GetBlockSubsidy(nHeight), so the coinbase of
     * the block at PREMINE_HEIGHT may spend the sum of the two plus fees.
     */
    CAmount GetPremineAmount(int nHeight) const;

    /**
     * Returns the vector of active funding streams as of the given height.
     */
    std::vector<std::pair<FSInfo, FundingStream>> GetActiveFundingStreams(int nHeight) const;

    /**
     * Returns the vector of active funding stream elements as of the given height.
     */
    std::set<FundingStreamElement> GetActiveFundingStreamElements(int nHeight) const;

    /**
     * Returns the active funding stream elements at the given height, with
     * values determined based upon the specified block subsidy amount. This
     * should always be set to the value returned by `GetBlockSubsidy` for the
     * given height; it is passed explicitly rather than derived internally
     * as many call sites will have already called `GetBlockSubsidy` directly
     * for other purposes.
     */
    std::set<FundingStreamElement> GetActiveFundingStreamElements(
        int nHeight,
        CAmount blockSubsidy) const;

    /**
     * Returns the vector of one-time lockbox disbursements occurring at the
     * given height.
     */
    std::vector<OnetimeLockboxDisbursement> GetLockboxDisbursementsForHeight(int nHeight) const;

    /**
     * A set of features that have been explicitly force-enabled
     * via the CLI, overriding block-height based decisions for
     * this feature.
     */
    std::set<ConsensusFeature> vRequiredFeatures;

    /**
     * Default block height at which the future timestamp soft fork rule activates.
     *
     * Genesis blocks are hard-coded into the binary for all networks
     * (mainnet, testnet, regtest), and have now-ancient timestamps. So we need to
     * handle the case where we might use the genesis block's timestamp as the
     * median-time-past.
     *
     * GetMedianTimePast() is implemented such that the chosen block is the
     * median of however many blocks we are able to select up to
     * nMedianTimeSpan = 11. For example, if nHeight == 6:
     *
     *    ,-<pmedian  ,-<pbegin            ,-<pend
     *   [-, -, -, -, 0, 1, 2, 3, 4, 5, 6] -
     *
     * and thus pbegin[(pend - pbegin)/2] will select block height 3, assuming
     * that the block timestamps are all greater than the genesis block's
     * timestamp. For regtest mode, this is a valid assumption; we generate blocks
     * deterministically and in-order. For mainnet it was true in practice, and
     * we aren't going to be starting a new chain linked directly from the mainnet
     * genesis block.
     *
     * Therefore, for regtest and mainnet we only risk using the regtest genesis
     * block's timestamp for nHeight < 2 (as GetMedianTimePast() uses floor division).
     *
     * Separately, for mainnet this is also necessary because there was a long time
     * between starting to find the mainnet genesis block (which was mined with a
     * single laptop) and mining the block at height 1. For any new mainnet chain
     * using Zcash code, the soft fork rule would be enabled from the start so that
     * miners would limit their timestamps accordingly.
     *
     * For testnet, the future timestamp soft fork rule was violated for many
     * blocks prior to Blossom activation. At Blossom, the time threshold for the
     * (testnet-specific) minimum difficulty rule was changed in such a way that
     * starting from shortly after the Blossom activation, no further blocks
     * violate the soft fork rule. So for testnet we override the soft fork
     * activation height in chainparams.cpp.
     */
    int nFutureTimestampSoftForkHeight = 2;

    int nTemporaryOrchardDisablingSoftForkHeight = Consensus::NetworkUpgrade::NO_ACTIVATION_HEIGHT;

    /** Proof of work parameters */
    unsigned int nEquihashN = 0;
    unsigned int nEquihashK = 0;
    uint256 powLimit;
    std::optional<uint32_t> nPowAllowMinDifficultyBlocksAfterHeight;
    bool fPowNoRetargeting;
    int64_t nPowAveragingWindow;
    int64_t nPowMaxAdjustDown;
    int64_t nPowMaxAdjustUp;
    int64_t nPreBlossomPowTargetSpacing;
    int64_t nPostBlossomPowTargetSpacing;

    int64_t PoWTargetSpacing(int nHeight) const;
    int64_t AveragingWindowTimespan(int nHeight) const;
    int64_t MinActualTimespan(int nHeight) const;
    int64_t MaxActualTimespan(int nHeight) const;

    uint256 nMinimumChainWork;
};
} // namespace Consensus

#endif // BITCOIN_CONSENSUS_PARAMS_H

// ============================================================================
//  NightFyre Frameworks
//  ps5-mono-overlay - Native PlayStation 5 Overlay Library
//  Version: 0.3.0
//
//  Resident host integration and request dispatch.
//
//  Repository:
//  https://github.com/xCENTx/ps5-mono-overlay
// ============================================================================

// Included in the private namespace of the validated reference host.
// Only Application.Update calls the native renderer.
// Shared request/response state between the worker and UI callback.
NF::Overlay::Host::Session nfSession;
NF::Overlay::Wire::Request nfInbox;
NF::Overlay::Wire::Request nfIncoming;
NF::Overlay::Wire::Response nfAck;
bool nfPending = false;
bool nfAckReady = false;
std::uint64_t nfLastRefresh = 0;

constexpr const char* nfInputPath = PBZ_RUNTIME_DIR "/input.bin";
constexpr const char* nfInputTemp = PBZ_RUNTIME_DIR "/input.tmp";
constexpr const char* nfRequestPath = PBZ_RUNTIME_DIR "/request.bin";
constexpr const char* nfResponsePath = PBZ_RUNTIME_DIR "/response.bin";
constexpr const char* nfResponseTemp = PBZ_RUNTIME_DIR "/response.tmp";

void nightfyre_overlay_tick()
{
    // The worker holds this lock only while copying records, never while doing file IO.
    if (pthread_mutex_trylock(&g_packet_lock) != 0)
        return;
    if (nfPending)
    {
        nfAck = nfSession.Process(nfInbox);
        nfPending = false;
        nfAckReady = true;
    }
    else
    {
        timespec now{};
        if (clock_gettime(CLOCK_MONOTONIC, &now) == 0)
        {
            const auto ms = std::uint64_t(now.tv_sec) * 1000 + std::uint64_t(now.tv_nsec) / 1000000;
            if (ms - nfLastRefresh >= 100)
            {
                nfLastRefresh = ms;
                nfSession.Refresh();
            }
        }
    }
    pthread_mutex_unlock(&g_packet_lock);
}

// The worker handles mailbox IO and controller samples, not managed widgets.
[[noreturn]] void nightfyre_overlay_worker()
{
    using namespace NF::Overlay::Wire;
    Header last{};
    Response reply{};
    bool publish = false;
    Op replyOp = Op::Hello;
    NF::Overlay::Host::PadReader pad(
        {sceUserServiceGetForegroundUser, scePadGetHandle, scePadOpen, scePadReadState, scePadClose});
    PadSnapshot lastInput{};
    std::uint64_t padOwner = 0, leaseOwner = 0, leaseSequence = 0, leaseUntil = 0;
    log_line("NightFyre Overlay: local command channel ready");
    record_stage("overlay_ready");
    for (;;)
    {
        pthread_mutex_lock(&g_packet_lock);
        if (nfAckReady)
        {
            reply = nfAck;
            replyOp = nfInbox.header.op;
            nfAckReady = false;
            publish = true;
        }
        const bool idle = !nfPending;
        const auto inputOwner = nfSession.InputOwner();
        const auto inputLease = nfSession.InputLease();
        pthread_mutex_unlock(&g_packet_lock);

        if (publish)
        {
            // Retry an unsuccessful publication, not the already executed operation.
            publish = !pbz_io_publish(nfResponseTemp, nfResponsePath, &reply, sizeof reply);
            if (!publish && replyOp != Op::Frame && replyOp != Op::Status)
                log_line("NightFyre Overlay: operation=%u result=%u visible=%u", static_cast<unsigned>(replyOp),
                         reply.error, reply.visible);
        }

        if (idle && !publish)
        {
            FILE* fp = pbz_fopen(nfRequestPath, "rb");
            if (fp)
            {
                Header h{};
                if (std::fread(&h, 1, sizeof h, fp) == sizeof h && ValidHeader(h) && !SameRequest(h, last))
                {
                    nfIncoming.header = h;
                    const auto bytes = sizeof nfIncoming.commands;
                    if (std::fread(nfIncoming.commands, 1, bytes, fp) == bytes && std::fgetc(fp) == EOF &&
                        !std::ferror(fp))
                    {
                        pthread_mutex_lock(&g_packet_lock);
                        if (!nfPending)
                        {
                            nfInbox = nfIncoming;
                            nfPending = true;
                            last = h;
                        }
                        pthread_mutex_unlock(&g_packet_lock);
                    }
                }
                std::fclose(fp);
            }
        }
        // Only sample while the current client has explicitly requested input.
        // Publish a tiny record on change or heartbeat, not a full drawing message.
        timespec now{};
        if (clock_gettime(CLOCK_MONOTONIC, &now) == 0)
        {
            const auto ms = std::uint64_t(now.tv_sec) * 1000 + std::uint64_t(now.tv_nsec) / 1000000;
            if (inputOwner != leaseOwner || inputLease != leaseSequence)
            {
                leaseOwner = inputOwner;
                leaseSequence = inputLease;
                leaseUntil = ms + 5000;
            }
            const auto activeOwner = (inputOwner && ms < leaseUntil) ? inputOwner : 0;
            if (activeOwner != padOwner)
            {
                pad.Stop();
                lastInput = {};
                padOwner = activeOwner;
            }
            if (padOwner)
            {
                const auto reading = pad.Read(ms);
                PadSnapshot sample{};
                sample.session = padOwner;
                sample.sampledAt = ms;
                sample.buttons = reading.buttons;
                sample.connected = reading.connected ? 1u : 0u;
                if (lastInput.session != sample.session || lastInput.buttons != sample.buttons ||
                    lastInput.connected != sample.connected || ms - lastInput.sampledAt >= 250)
                {
                    if (pbz_io_publish(nfInputTemp, nfInputPath, &sample, sizeof sample))
                        lastInput = sample;
                }
            }
        }
        else if (padOwner)
        {
            pad.Stop();
            lastInput = {};
            padOwner = 0;
        }
        usleep(16000);
    }
}

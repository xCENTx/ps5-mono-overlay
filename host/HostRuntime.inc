// Included in the private namespace of the validated reference host.
// Only Application.Update calls the native renderer.
NF::Overlay::Host::Session nfSession;
NF::Overlay::Wire::Request nfInbox, nfIncoming;
NF::Overlay::Wire::Response nfAck;
bool nfPending = false, nfAckReady = false;
std::uint64_t nfLastRefresh = 0;

constexpr const char* nfRequestPath = "/data/NightFyreOverlay-v1/runtime/request.bin";
constexpr const char* nfResponsePath = "/data/NightFyreOverlay-v1/runtime/response.bin";
constexpr const char* nfResponseTemp = "/data/NightFyreOverlay-v1/runtime/response.tmp";

void nightfyre_overlay_tick()
{
    // The worker holds this lock only while copying records, never while doing file IO.
    if (pthread_mutex_trylock(&g_packet_lock) != 0) return;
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

[[noreturn]] void nightfyre_overlay_worker()
{
    using namespace NF::Overlay::Wire;
    Header last{};
    Response reply{};
    bool publish = false;
    Op replyOp = Op::Hello;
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
        pthread_mutex_unlock(&g_packet_lock);

        if (publish)
        {
            // Retry an unsuccessful publication, not the already executed operation.
            publish = !pbz_io_publish(nfResponseTemp, nfResponsePath, &reply, sizeof reply);
            if (!publish && replyOp != Op::Frame && replyOp != Op::Status)
                log_line("NightFyre Overlay: operation=%u result=%u visible=%u",
                    static_cast<unsigned>(replyOp), reply.error, reply.visible);
        }

        if (idle && !publish)
        {
            FILE* fp = pbz_fopen(nfRequestPath, "rb");
            if (fp)
            {
                Header h{};
                if (std::fread(&h, 1, sizeof h, fp) == sizeof h &&
                    ValidHeader(h) && !SameRequest(h, last))
                {
                    nfIncoming.header = h;
                    const auto bytes = sizeof nfIncoming.commands;
                    if (std::fread(nfIncoming.commands, 1, bytes, fp) == bytes &&
                        std::fgetc(fp) == EOF && !std::ferror(fp))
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
        usleep(16000);
    }
}

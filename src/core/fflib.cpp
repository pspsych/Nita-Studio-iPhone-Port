// FFmpeg dentro de la app. Entiende las órdenes de línea de comandos que usa el editor y las hace con las
// bibliotecas (libavformat, libavcodec, libavfilter), siguiendo los mismos pasos que el programa ffmpeg.
#include "util.h"
#include <atomic>
#include <cmath>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <map>
#include <mutex>
#include <thread>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavfilter/avfilter.h>
#include <libavfilter/buffersink.h>
#include <libavfilter/buffersrc.h>
#include <libavformat/avformat.h>
#include <libavutil/display.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libavutil/pixdesc.h>
}

struct Proc::Task {
    std::vector<std::string> args; bool pipe = false; std::thread th; std::mutex mx; std::condition_variable cv; std::deque<Bytes> q; size_t queued = 0, head = 0; bool done = false; std::atomic<bool> stop{false}; int rc = 1; std::string log;
    bool put(const uint8_t* d, size_t n) { std::unique_lock<std::mutex> l(mx); cv.wait(l, [&] { return stop || queued < (32u << 20); }); if (stop) return false; q.emplace_back(d, d + n); queued += n; cv.notify_all(); return true; }
};
static thread_local std::string* t_log = nullptr;
static void onLog(void* c, int level, const char* f, va_list v) { if (!t_log || level > AV_LOG_INFO) return; static thread_local int prefix = 1; char b[1024]; av_log_format_line(c, level, f, v, b, sizeof b, &prefix); t_log->append(b); if (t_log->size() > 12000) t_log->erase(0, t_log->size() - 8000); }

namespace {
using Opts = std::vector<std::pair<std::string, std::string>>;
const char* get(const Opts& o, const char* k) { const char* r = nullptr; for (auto& p : o) if (p.first == k) r = p.second.c_str(); return r; }
std::string errStr(int e) { char b[128]; av_strerror(e, b, sizeof b); return b; }
struct Fail { std::string what; };
[[noreturn]] void die(const std::string& s) { throw Fail{s}; }
int ck(int r, const char* what) { if (r < 0) die(std::string(what) + ": " + errStr(r)); return r; }

struct Input { AVFormatContext* f = nullptr; int64_t offset = 0; bool eof = false; double last = -1e18; };
// Un flujo de principio a fin: descodificador -> filtros -> codificador (o tubería en bruto).
struct Flow {
    Input* in = nullptr; AVStream* is = nullptr; AVCodecContext *dec = nullptr, *enc = nullptr; AVFilterGraph* g = nullptr; AVFilterContext *src = nullptr, *sink = nullptr; AVStream* os = nullptr; bool video = false, finished = false, flushed = false;
    int gw = 0, gh = 0, gfmt = -1; int64_t next = 0, lastPts = AV_NOPTS_VALUE, lastDur = 0; AVFrame* prev = nullptr; int frames = 0; int64_t audioNext = AV_NOPTS_VALUE;
};
struct Job {
    Proc::Task& t; Opts global, out; std::vector<std::pair<Opts, std::string>> ins; std::string target; std::deque<Input> in; std::deque<Flow> fl; AVFormatContext* oc = nullptr; bool header = false; std::vector<AVPacket*> held; AVPacket* pk = av_packet_alloc(); AVFrame *fr = av_frame_alloc(), *ff = av_frame_alloc(); double seek = 0; int maxFrames = -1; bool raw = false;
    explicit Job(Proc::Task& x) : t(x) {}
    ~Job() {
        for (auto& f : fl) { avcodec_free_context(&f.dec); avcodec_free_context(&f.enc); avfilter_graph_free(&f.g); av_frame_free(&f.prev); }
        for (auto& i : in) avformat_close_input(&i.f); for (auto* p : held) av_packet_free(&p); if (oc) { if (oc->pb && !(oc->oformat->flags & AVFMT_NOFILE)) avio_closep(&oc->pb); avformat_free_context(oc); } av_packet_free(&pk); av_frame_free(&fr); av_frame_free(&ff);
    }
    static int interrupted(void* p) { return static_cast<Job*>(p)->t.stop; }
    void parse() {
        Opts cur; for (size_t i = 1; i < t.args.size(); ++i) { const std::string& a = t.args[i]; if (a == "-i") { if (++i >= t.args.size()) die("missing input"); ins.push_back({cur, t.args[i]}); cur.clear(); } else if (a == "-y" || a == "-an" || a == "-vn" || a == "-sn" || a == "-hide_banner" || a == "-version") cur.push_back({a.substr(1), ""}); else if (a.size() > 1 && a[0] == '-') { if (++i >= t.args.size()) die("missing value for " + a); if (a == "-v") continue; cur.push_back({a.substr(1), t.args[i]}); } else target = a; } out = cur;
    }
    void openInputs() {
        for (auto& p : ins) {
            in.emplace_back(); Input& x = in.back(); const Opts& o = p.first; const AVInputFormat* fmtIn = nullptr; AVDictionary* d = nullptr; const char* f = get(o, "f"); if (f && !(fmtIn = av_find_input_format(f))) die(std::string("Unknown input format: ") + f);
            if (const char* v = get(o, "ar")) av_dict_set(&d, "sample_rate", v, 0); if (const char* v = get(o, "ac")) av_dict_set(&d, "ch_layout", (std::string(v) + "c").c_str(), 0); if (const char* v = get(o, "pix_fmt")) av_dict_set(&d, "pixel_format", v, 0); if (const char* v = get(o, "s")) av_dict_set(&d, "video_size", v, 0); if (const char* v = get(o, "r")) av_dict_set(&d, "framerate", v, 0);
            x.f = avformat_alloc_context(); x.f->interrupt_callback = {interrupted, this}; int r = avformat_open_input(&x.f, p.second.c_str(), fmtIn, &d); av_dict_free(&d); if (r < 0) die(p.second + ": " + errStr(r)); ck(avformat_find_stream_info(x.f, nullptr), "Could not find stream info");
            int64_t st = x.f->start_time != AV_NOPTS_VALUE ? x.f->start_time : 0; if (const char* v = get(o, "ss")) { seek = atof(v); int64_t ts = st + (int64_t)std::llround(seek * AV_TIME_BASE), go = ts; if (!(x.f->iformat->flags & AVFMT_SEEK_TO_PTS)) for (unsigned i = 0; i < x.f->nb_streams; ++i) if (x.f->streams[i]->codecpar->video_delay) { go -= 3 * AV_TIME_BASE / 23; break; } if (avformat_seek_file(x.f, -1, INT64_MIN, go, go, 0) < 0) av_log(x.f, AV_LOG_WARNING, "could not seek\n"); x.offset = ts; } else x.offset = st;
        }
    }
    Flow* add(Input& i, AVMediaType ty) {
        int s = av_find_best_stream(i.f, ty, -1, -1, nullptr, 0); if (s < 0) return nullptr; if (ty == AVMEDIA_TYPE_VIDEO && (i.f->streams[s]->disposition & AV_DISPOSITION_ATTACHED_PIC) && get(out, "vf")) {} fl.emplace_back(); Flow& f = fl.back(); f.in = &i; f.is = i.f->streams[s]; f.video = ty == AVMEDIA_TYPE_VIDEO;
        const AVCodec* c = avcodec_find_decoder(f.is->codecpar->codec_id); if (!c) die("Decoder not found"); f.dec = avcodec_alloc_context3(c); ck(avcodec_parameters_to_context(f.dec, f.is->codecpar), "decoder"); f.dec->pkt_timebase = f.is->time_base; f.dec->thread_count = 0; if (f.video) f.dec->framerate = av_guess_frame_rate(i.f, f.is, nullptr); ck(avcodec_open2(f.dec, c, nullptr), "Could not open decoder"); return &f;
    }
    static std::string join(const AVCodec* c, bool pix) { std::string s; if (pix) { for (auto* p = c->pix_fmts; p && *p != AV_PIX_FMT_NONE; ++p) s += (s.empty() ? "" : "|") + std::string(av_get_pix_fmt_name(*p)); } else for (auto* p = c->sample_fmts; p && *p != AV_SAMPLE_FMT_NONE; ++p) s += (s.empty() ? "" : "|") + std::string(av_get_sample_fmt_name(*p)); return s; }
    const AVCodec* encoder(Flow& f) {
        if (const char* n = get(out, f.video ? "c:v" : "c:a")) { const AVCodec* c = avcodec_find_encoder_by_name(n); if (!c) die(std::string("Unknown encoder '") + n + "'"); return c; } AVCodecID id = f.video ? oc->oformat->video_codec : oc->oformat->audio_codec; const AVCodec* c = avcodec_find_encoder(id); if (!c) die("No encoder for this format"); return c;
    }
    void buildGraph(Flow& f, const AVFrame* x) {
        avfilter_graph_free(&f.g); f.g = avfilter_graph_alloc(); std::string chain; char b[256]; const AVCodec* c = raw ? nullptr : encoder(f);
        if (f.video) {
            f.src = avfilter_graph_alloc_filter(f.g, avfilter_get_by_name("buffer"), "in"); AVBufferSrcParameters* p = av_buffersrc_parameters_alloc(); p->format = x->format; p->width = x->width; p->height = x->height; p->time_base = f.is->time_base; p->frame_rate = f.dec->framerate; p->sample_aspect_ratio = x->sample_aspect_ratio.num ? x->sample_aspect_ratio : f.is->sample_aspect_ratio; p->color_space = x->colorspace; p->color_range = x->color_range; ck(av_buffersrc_parameters_set(f.src, p), "filter"); av_free(p); ck(avfilter_init_dict(f.src, nullptr), "filter");
            const AVPacketSideData* sd = av_packet_side_data_get(f.is->codecpar->coded_side_data, f.is->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);   // videos grabados con el teléfono de lado
            if (sd) { const int32_t* m = (const int32_t*)sd->data; double th = -std::round(av_display_rotation_get(m)); th -= 360 * std::floor(th / 360 + 0.9 / 360); auto a = [&](const char* s) { chain += std::string(chain.empty() ? "" : ",") + s; }; if (std::fabs(th - 90) < 1) a(m[3] > 0 ? "transpose=cclock_flip" : "transpose=clock"); else if (std::fabs(th - 180) < 1) { if (m[0] < 0) a("hflip"); if (m[4] < 0) a("vflip"); } else if (std::fabs(th - 270) < 1) a(m[3] < 0 ? "transpose=clock_flip" : "transpose=cclock"); }
            if (const char* v = get(out, "vf")) chain += (chain.empty() ? "" : ",") + std::string(v); const char* pf = get(out, "pix_fmt"); std::string l = pf ? pf : c ? join(c, true) : ""; if (!l.empty()) chain += (chain.empty() ? "" : ",") + ("format=pix_fmts=" + l); if (chain.empty()) chain = "null"; ck(avfilter_graph_create_filter(&f.sink, avfilter_get_by_name("buffersink"), "out", nullptr, nullptr, f.g), "filter");
        } else {
            char ly[64]; av_channel_layout_describe(&x->ch_layout, ly, sizeof ly); snprintf(b, sizeof b, "time_base=1/%d:sample_rate=%d:sample_fmt=%s:channel_layout=%s", x->sample_rate, x->sample_rate, av_get_sample_fmt_name((AVSampleFormat)x->format), ly); ck(avfilter_graph_create_filter(&f.src, avfilter_get_by_name("abuffer"), "in", b, nullptr, f.g), "filter"); std::string fm = c ? join(c, false) : "s16"; chain = "aformat=sample_fmts=" + fm; if (const char* v = get(out, "ar")) chain += std::string(":sample_rates=") + v; if (const char* v = get(out, "ac")) { AVChannelLayout q{}; av_channel_layout_default(&q, atoi(v)); av_channel_layout_describe(&q, ly, sizeof ly); chain += std::string(":channel_layouts=") + ly; av_channel_layout_uninit(&q); } ck(avfilter_graph_create_filter(&f.sink, avfilter_get_by_name("abuffersink"), "out", nullptr, nullptr, f.g), "filter");
        }
        AVFilterInOut *o = avfilter_inout_alloc(), *i = avfilter_inout_alloc(); o->name = av_strdup("in"); o->filter_ctx = f.src; o->pad_idx = 0; o->next = nullptr; i->name = av_strdup("out"); i->filter_ctx = f.sink; i->pad_idx = 0; i->next = nullptr; int r = avfilter_graph_parse_ptr(f.g, chain.c_str(), &i, &o, nullptr); avfilter_inout_free(&i); avfilter_inout_free(&o); ck(r, "Could not create filters"); ck(avfilter_graph_config(f.g, nullptr), "Could not set up filters"); f.gw = x->width; f.gh = x->height; f.gfmt = x->format; if (f.enc && !f.video && f.enc->frame_size) av_buffersink_set_frame_size(f.sink, (unsigned)f.enc->frame_size);
    }
    void openEncoder(Flow& f, const AVFrame* x) {
        const AVCodec* c = encoder(f); f.enc = avcodec_alloc_context3(c); AVDictionary* d = nullptr;
        if (f.video) { f.enc->width = x->width; f.enc->height = x->height; f.enc->pix_fmt = (AVPixelFormat)x->format; f.enc->sample_aspect_ratio = av_buffersink_get_sample_aspect_ratio(f.sink); AVRational fr = av_buffersink_get_frame_rate(f.sink); if (!fr.num) fr = {25, 1}; f.enc->framerate = fr; f.enc->time_base = av_inv_q(fr); f.enc->color_range = x->color_range; f.enc->colorspace = x->colorspace; f.enc->color_primaries = x->color_primaries; f.enc->color_trc = x->color_trc; f.enc->chroma_sample_location = x->chroma_location;
            for (auto k : {"profile", "level", "crf", "preset"}) { const char* v = get(out, (std::string(k) + ":v").c_str()); if (!v) v = get(out, k); if (v) av_dict_set(&d, k, v, 0); } }
        else { f.enc->sample_rate = av_buffersink_get_sample_rate(f.sink); f.enc->sample_fmt = (AVSampleFormat)av_buffersink_get_format(f.sink); av_buffersink_get_ch_layout(f.sink, &f.enc->ch_layout); f.enc->time_base = {1, f.enc->sample_rate}; }
        if (const char* v = get(out, f.video ? "q:v" : "q:a")) { f.enc->flags |= AV_CODEC_FLAG_QSCALE; f.enc->global_quality = (int)(FF_QP2LAMBDA * atof(v)); } if (const char* v = get(out, f.video ? "b:v" : "b:a")) av_dict_set(&d, "b", v, 0); if (const char* v = get(out, "strict")) f.enc->strict_std_compliance = atoi(v); if (oc->oformat->flags & AVFMT_GLOBALHEADER) f.enc->flags |= AV_CODEC_FLAG_GLOBAL_HEADER; f.enc->thread_count = 0; int r = avcodec_open2(f.enc, c, &d); av_dict_free(&d); ck(r, "Could not open encoder"); if (!f.video && f.enc->frame_size && !(c->capabilities & AV_CODEC_CAP_VARIABLE_FRAME_SIZE)) av_buffersink_set_frame_size(f.sink, (unsigned)f.enc->frame_size); ck(avcodec_parameters_from_context(f.os->codecpar, f.enc), "encoder"); f.os->time_base = f.enc->time_base; if (f.video) { f.os->avg_frame_rate = f.enc->framerate; f.os->sample_aspect_ratio = f.enc->sample_aspect_ratio; }
    }
    void mux(AVPacket* p) {
        if (!header) { held.push_back(av_packet_clone(p)); for (auto& f : fl) if (!f.enc && !f.finished) return; start(); return; } Flow* f = nullptr; for (auto& x : fl) if (x.os->index == p->stream_index) f = &x; av_packet_rescale_ts(p, f->enc->time_base, f->os->time_base); ck(av_interleaved_write_frame(oc, p), "Could not write");
    }
    void start() { if (header) return; for (auto& f : fl) if (!f.enc) die("Nothing was decoded from a stream"); AVDictionary* d = nullptr; if (const char* v = get(out, "movflags")) av_dict_set(&d, "movflags", v, 0); if (get(out, "strict")) oc->strict_std_compliance = atoi(get(out, "strict")); int r = avformat_write_header(oc, &d); av_dict_free(&d); ck(r, "Could not write the header"); header = true; auto h = std::move(held); held.clear(); for (auto* p : h) { mux(p); av_packet_free(&p); } }
    void encode(Flow& f, AVFrame* x) {
        if (raw || pipeEnc) { if (raw) { if (f.video) { int n = av_image_get_buffer_size((AVPixelFormat)x->format, x->width, x->height, 1); Bytes b((size_t)n); av_image_copy_to_buffer(b.data(), n, x->data, x->linesize, (AVPixelFormat)x->format, x->width, x->height, 1); if (!t.put(b.data(), b.size())) die("stopped"); } else if (!t.put(x->data[0], (size_t)x->nb_samples * x->ch_layout.nb_channels * 2)) die("stopped"); return; } }
        if (x) { x->pict_type = AV_PICTURE_TYPE_NONE; if (f.video && (f.enc->flags & AV_CODEC_FLAG_QSCALE)) x->quality = f.enc->global_quality; } ck(avcodec_send_frame(f.enc, x), "Could not encode"); AVPacket* p = av_packet_alloc(); int r; try { while ((r = avcodec_receive_packet(f.enc, p)) >= 0) { if (pipeEnc) { if (!t.put(p->data, (size_t)p->size)) die("stopped"); } else { p->stream_index = f.os->index; if (f.video && !p->duration) p->duration = 1; mux(p); } av_packet_unref(p); } } catch (...) { av_packet_free(&p); throw; } av_packet_free(&p); if (r != AVERROR(EAGAIN) && r != AVERROR_EOF) ck(r, "Could not encode");
    }
    bool pipeEnc = false;
    void emit(Flow& f, AVFrame* x) {   // cuadros por segundo constantes: repite o salta igual que ffmpeg
        if (!raw && !f.enc) { if (pipeEnc && !f.os) f.os = avformat_new_stream(oc, nullptr); openEncoder(f, x); } if (!f.video) { if (!raw) { x->pts = x->pts == AV_NOPTS_VALUE ? AV_NOPTS_VALUE : av_rescale_q(x->pts, av_buffersink_get_time_base(f.sink), f.enc->time_base); } encode(f, x); return; }
        if (pipeEnc) { x->pts = f.frames; encode(f, x); f.frames++; if (maxFrames > 0 && f.frames >= maxFrames) f.finished = true; return; }
        AVRational fr = av_buffersink_get_frame_rate(f.sink); if (!fr.num) fr = {25, 1}; double pos = x->pts == AV_NOPTS_VALUE ? (double)f.next : (double)x->pts * av_q2d(av_buffersink_get_time_base(f.sink)) * av_q2d(fr); double delta = pos - (double)f.next + 1; int nb = 1; if (delta < -1.1 + 1) nb = 0; else if (delta > 1.1 + 0.0) nb = (int)std::lrint(delta); if (nb < 0) nb = 0;
        for (int i = 0; i < nb; ++i) { AVFrame* s = i < nb - 1 && f.prev ? f.prev : x; s->pts = f.next++; encode(f, s); f.frames++; if (maxFrames > 0 && f.frames >= maxFrames) { f.finished = true; return; } } av_frame_free(&f.prev); f.prev = av_frame_clone(x);
    }
    void drain(Flow& f) { while (!f.finished) { int r = av_buffersink_get_frame(f.sink, ff); if (r == AVERROR(EAGAIN) || r == AVERROR_EOF) return; ck(r, "Could not filter"); emit(f, ff); av_frame_unref(ff); } }
    void decoded(Flow& f, AVFrame* x) {
        if (f.video) { x->pts = x->best_effort_timestamp; if (x->pts == AV_NOPTS_VALUE) x->pts = f.lastPts == AV_NOPTS_VALUE ? av_rescale_q(f.in->offset, AVRational{1, AV_TIME_BASE}, f.is->time_base) : f.lastPts + f.lastDur; int64_t raw = x->pts; int64_t dur = x->duration; if (dur <= 0 && f.dec->framerate.num) dur = av_rescale_q(1, av_inv_q(f.dec->framerate), f.is->time_base); f.lastPts = raw; f.lastDur = dur; int64_t off = av_rescale_q(f.in->offset, AVRational{1, AV_TIME_BASE}, f.is->time_base); if (seek > 0 && raw < off) return; x->pts = raw - off; }
        else { int64_t p = x->best_effort_timestamp != AV_NOPTS_VALUE ? x->best_effort_timestamp : x->pts; AVRational tb{1, x->sample_rate}; int64_t o = av_rescale_q(f.in->offset, AVRational{1, AV_TIME_BASE}, tb); int64_t q = p == AV_NOPTS_VALUE ? f.audioNext : av_rescale_q(p, f.is->time_base, tb) - o; if (q == AV_NOPTS_VALUE) q = 0; if (f.audioNext != AV_NOPTS_VALUE && std::llabs(q - f.audioNext) < x->sample_rate / 50) q = f.audioNext; x->pts = q; f.audioNext = q + x->nb_samples; }
        if (!f.g || (f.video && (x->width != f.gw || x->height != f.gh)) || x->format != f.gfmt) { if (f.g) { ck(av_buffersrc_add_frame_flags(f.src, nullptr, 0), "filter"); drain(f); } buildGraph(f, x); if (!f.video && !raw && !f.enc) openEncoder(f, nullptr); } ck(av_buffersrc_add_frame_flags(f.src, x, AV_BUFFERSRC_FLAG_KEEP_REF), "Could not filter"); drain(f);
    }
    void feed(Flow& f, AVPacket* p) { int r = avcodec_send_packet(f.dec, p); if (r < 0 && r != AVERROR_EOF && r != AVERROR(EAGAIN)) return; while (!f.finished && (r = avcodec_receive_frame(f.dec, fr)) >= 0) { decoded(f, fr); av_frame_unref(fr); } }
    void finish(Flow& f) { if (!f.finished) feed(f, nullptr); if (f.g && !f.finished) { if (f.video) { int64_t off = av_rescale_q(f.in->offset, AVRational{1, AV_TIME_BASE}, f.is->time_base); ck(av_buffersrc_close(f.src, f.lastPts - off + f.lastDur, 0), "filter"); } else ck(av_buffersrc_add_frame_flags(f.src, nullptr, 0), "filter"); drain(f); } f.finished = true; flush(f); }
    void flush(Flow& f) { if (raw || !f.enc || f.flushed) return; f.flushed = true; encode(f, nullptr); }
    int run() {
        parse(); if (get(out, "version") || (ins.empty() && !get(global, "x") && target.empty())) { std::string s = std::string("ffmpeg version ") + av_version_info() + " Copyright (c) the FFmpeg developers\n"; if (t.pipe) t.put((const uint8_t*)s.data(), s.size()); return 0; }
        openInputs(); if (target.empty()) { for (size_t i = 0; i < in.size(); ++i) av_dump_format(in[i].f, (int)i, ins[i].second.c_str(), 0); return 1; }
        const char* f = get(out, "f"); std::string of = f ? f : ""; raw = target == "-" && (of == "rawvideo" || of == "s16le"); pipeEnc = target == "-" && of == "image2pipe"; if (const char* n = get(out, "frames:v")) maxFrames = atoi(n); if (target == "-" && !raw && !pipeEnc) die("Unsupported pipe format");
        if (pipeEnc) oc = avformat_alloc_context(), oc->oformat = av_guess_format("image2pipe", nullptr, nullptr); else if (!raw) ck(avformat_alloc_output_context2(&oc, nullptr, f, target.c_str()), "Unknown output format");
        bool v = !get(out, "vn") && of != "s16le" && (raw || oc->oformat->video_codec != AV_CODEC_ID_NONE), a = !get(out, "an") && of != "rawvideo" && !pipeEnc && (raw || oc->oformat->audio_codec != AV_CODEC_ID_NONE); bool hv = false, ha = false; for (auto& i : in) { if (v && !hv) hv = add(i, AVMEDIA_TYPE_VIDEO) != nullptr; if (a && !ha) ha = add(i, AVMEDIA_TYPE_AUDIO) != nullptr; } if (fl.empty()) die("Output file does not contain any stream");
        if (!raw && !pipeEnc) { for (auto& x : fl) { x.os = avformat_new_stream(oc, nullptr); } if (!(oc->oformat->flags & AVFMT_NOFILE)) ck(avio_open(&oc->pb, target.c_str(), AVIO_FLAG_WRITE), "Could not open the output file"); }
        for (auto& i : in) for (unsigned s = 0; s < i.f->nb_streams; ++s) { bool used = false; for (auto& x : fl) used |= x.is == i.f->streams[s]; if (!used) i.f->streams[s]->discard = AVDISCARD_ALL; }
        for (;;) {
            if (t.stop) die("stopped"); Input* n = nullptr; bool all = true; for (auto& x : fl) all &= x.finished; if (all) break; for (auto& i : in) if (!i.eof && (!n || i.last < n->last)) n = &i; if (!n) break; int r = av_read_frame(n->f, pk); if (r == AVERROR(EAGAIN)) continue; if (r < 0) { n->eof = true; for (auto& x : fl) if (x.in == n) finish(x); continue; }
            int64_t ts = pk->dts != AV_NOPTS_VALUE ? pk->dts : pk->pts; if (ts != AV_NOPTS_VALUE) n->last = (double)ts * av_q2d(n->f->streams[pk->stream_index]->time_base); for (auto& x : fl) if (x.is == n->f->streams[pk->stream_index] && !x.finished) feed(x, pk); av_packet_unref(pk);
        }
        for (auto& x : fl) if (!x.finished) finish(x); else flush(x); if (!raw && !pipeEnc) { start(); ck(av_write_trailer(oc), "Could not finish the file"); if (!(oc->oformat->flags & AVFMT_NOFILE)) ck(avio_closep(&oc->pb), "Could not finish the file"); } return 0;
    }
};
}

bool Proc::start(const std::vector<std::string>& args, bool wantOut) {
    static std::once_flag once; std::call_once(once, [] { av_log_set_callback(onLog); }); task = std::make_shared<Task>(); task->args = args; task->pipe = wantOut; auto t = task;
    t->th = std::thread([t] { t_log = &t->log; int rc = 1; try { Job j(*t); rc = j.run(); } catch (const Fail& f) { t->log += f.what + "\n"; } catch (const std::exception& e) { t->log += std::string(e.what()) + "\n"; } t_log = nullptr; std::lock_guard<std::mutex> l(t->mx); t->rc = rc; t->done = true; t->cv.notify_all(); }); return true;
}
long Proc::read(void* buf, size_t n) {
    if (!task) return 0; Task& t = *task; size_t got = 0; std::unique_lock<std::mutex> l(t.mx);
    while (got < n) { t.cv.wait(l, [&] { return !t.q.empty() || t.done; }); if (t.q.empty()) break; Bytes& b = t.q.front(); size_t k = std::min(n - got, b.size() - t.head); memcpy((char*)buf + got, b.data() + t.head, k); got += k; t.head += k; t.queued -= k; if (t.head == b.size()) { t.q.pop_front(); t.head = 0; } t.cv.notify_all(); } return (long)got;
}
int Proc::wait() { if (!task) return -1; if (task->pipe) { std::lock_guard<std::mutex> l(task->mx); if (!task->done) { task->stop = true; task->cv.notify_all(); } } if (task->th.joinable()) task->th.join(); tail = task->log; int r = task->rc; task.reset(); return r; }
void Proc::kill() { if (!task) return; { std::lock_guard<std::mutex> l(task->mx); task->stop = true; task->cv.notify_all(); } wait(); }

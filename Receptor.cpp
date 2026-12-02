#include <gst/gst.h>
#include <cstdio>
#include <cstdlib>

static gboolean ao_mensagem(GstBus*, GstMessage * msg, gpointer loop) {
    if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_ERROR) {
        GError* err;
        gst_message_parse_error(msg, &err, nullptr);
        g_printerr("Erro em %s: %s\n", GST_OBJECT_NAME(msg->src), err->message);
        g_error_free(err);
        g_main_loop_quit((GMainLoop*)loop);
    }
    else if (GST_MESSAGE_TYPE(msg) == GST_MESSAGE_EOS) {
        g_main_loop_quit((GMainLoop*)loop);
    }
    return TRUE;
}

int main(int argc, char* argv[]) {
    gst_init(&argc, &argv);
    setvbuf(stdout, nullptr, _IONBF, 0);

    int porta = argc > 1 ? atoi(argv[1]) : 5000;
    int latencia = argc > 2 ? atoi(argv[2]) : 200; // buffer de jitter em ms

    // Elementos
    GstElement* pipeline = gst_pipeline_new("receptor");
    GstElement* src = gst_element_factory_make("udpsrc", "src");
    GstElement* jitter = gst_element_factory_make("rtpjitterbuffer", "jitter");
    GstElement* depay = gst_element_factory_make("rtpvp8depay", "depay");
    GstElement* dec = gst_element_factory_make("vp8dec", "dec");
    GstElement* conv = gst_element_factory_make("videoconvert", "conv");
    GstElement* sink = gst_element_factory_make("autovideosink", "sink");

    if (!pipeline || !src || !jitter || !depay || !dec || !conv || !sink) {
        g_printerr("Elemento nao encontrado. Verifique os plugins com gst-inspect-1.0\n");
        return 1;
    }

    // Configuracao (caps RTP obrigatorios na entrada UDP)
    GstCaps* caps = gst_caps_from_string("application/x-rtp,media=video,clock-rate=90000,encoding-name=VP8,payload=96");
    g_object_set(src, "port", porta, "caps", caps, nullptr);
    gst_caps_unref(caps);

    g_object_set(jitter, "latency", latencia, nullptr);

    // Montagem
    gst_bin_add_many(GST_BIN(pipeline), src, jitter, depay, dec, conv, sink, nullptr);
    if (!gst_element_link_many(src, jitter, depay, dec, conv, sink, nullptr)) {
        g_printerr("Falha ao ligar os elementos\n");
        return 1;
    }

    // Execucao
    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    GstBus* bus = gst_element_get_bus(pipeline);
    gst_bus_add_watch(bus, ao_mensagem, loop);
    gst_object_unref(bus);

    if (gst_element_set_state(pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
        g_printerr("Nao foi possivel iniciar o pipeline\n");
        return 1;
    }
    printf("Recebendo video na porta %d (VP8/RTP/UDP) | jitterbuffer %d ms\n", porta, latencia);
    g_main_loop_run(loop);

    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_object_unref(pipeline);
    g_main_loop_unref(loop);
    return 0;
}

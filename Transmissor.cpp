int main(int argc, char* argv[]) {
    gst_init(&argc, &argv);
    setvbuf(stdout, nullptr, _IONBF, 0);

    const char* host = argc > 1 ? argv[1] : "127.0.0.1";
    int porta = argc > 2 ? atoi(argv[2]) : 5000;
    bool cam = argc > 3 && strcmp(argv[3], "cam") == 0;
    double perda = argc > 4 ? atof(argv[4]) : 0;   // simulacao de rede
    int jitter = argc > 5 ? atoi(argv[5]) : 0;
    bool simular = perda > 0 || jitter > 0;

    // Elementos principais e bifurcacao (tee)
    GstElement* pipeline = gst_pipeline_new("transmissor");
    GstElement* fonte = gst_element_factory_make(cam ? "autovideosrc" : "videotestsrc", "fonte");
    GstElement* conv_in = gst_element_factory_make("videoconvert", "conv_in");
    GstElement* tee = gst_element_factory_make("tee", "tee");

    // Ramo 1: Reproducao local
    GstElement* q_local = gst_element_factory_make("queue", "q_local");
    GstElement* conv_loc = gst_element_factory_make("videoconvert", "conv_loc");
    GstElement* sink_loc = gst_element_factory_make("autovideosink", "sink_loc");

    // Ramo 2: Transmissao de rede
    GstElement* q_rede = gst_element_factory_make("queue", "q_rede");
    GstElement* conv_rede = gst_element_factory_make("videoconvert", "conv_rede");
    GstElement* enc = gst_element_factory_make("vp8enc", "enc");
    GstElement* pay = gst_element_factory_make("rtpvp8pay", "pay");
    GstElement* sim = simular ? gst_element_factory_make("netsim", "sim") : nullptr;
    GstElement* sink_rede = gst_element_factory_make("udpsink", "sink_rede");

    if (!pipeline || !fonte || !conv_in || !tee || !q_local || !conv_loc || !sink_loc ||
        !q_rede || !conv_rede || !enc || !pay || !sink_rede || (simular && !sim)) {
        g_printerr("Elemento nao encontrado. Verifique os plugins com gst-inspect-1.0\n");
        return 1;
    }

    // Configuracao
    if (!cam) g_object_set(fonte, "is-live", TRUE, "pattern", 0, nullptr); // padrao de teste SMPTE
    g_object_set(enc, "deadline", 1, "target-bitrate", 1000000, nullptr);   // baixa latencia, 1 Mbps
    g_object_set(pay, "pt", 96, nullptr);                                   // payload dinamico
    g_object_set(sink_rede, "host", host, "port", porta, nullptr);
    if (sim)  // netsim: descarta e atrasa pacotes para simular uma rede ruim
        g_object_set(sim, "drop-probability", (gfloat)(perda / 100.0),
            "delay-probability", jitter > 0 ? 1.0f : 0.0f,
            "min-delay", 0, "max-delay", jitter, nullptr);

    // Montagem
    gst_bin_add_many(GST_BIN(pipeline), fonte, conv_in, tee,
        q_local, conv_loc, sink_loc,
        q_rede, conv_rede, enc, pay, sink_rede, nullptr);

    gboolean ok = gst_element_link_many(fonte, conv_in, tee, nullptr) &&
        gst_element_link_many(q_local, conv_loc, sink_loc, nullptr);

    if (sim) {
        gst_bin_add(GST_BIN(pipeline), sim);
        ok = ok && gst_element_link_many(q_rede, conv_rede, enc, pay, sim, sink_rede, nullptr);
    }
    else {
        ok = ok && gst_element_link_many(q_rede, conv_rede, enc, pay, sink_rede, nullptr);
    }

    // Ligacao manual dos request pads do tee para as duas filas
    GstPad* tee_local_pad = gst_element_request_pad_simple(tee, "src_%u");
    GstPad* q_local_pad = gst_element_get_static_pad(q_local, "sink");
    GstPad* tee_rede_pad = gst_element_request_pad_simple(tee, "src_%u");
    GstPad* q_rede_pad = gst_element_get_static_pad(q_rede, "sink");

    if (!ok ||
        gst_pad_link(tee_local_pad, q_local_pad) != GST_PAD_LINK_OK ||
        gst_pad_link(tee_rede_pad, q_rede_pad) != GST_PAD_LINK_OK) {
        g_printerr("Falha ao ligar os elementos ou pads do tee\n");
        return 1;
    }
    gst_object_unref(q_local_pad);
    gst_object_unref(q_rede_pad);

    // Execucao
    GMainLoop* loop = g_main_loop_new(nullptr, FALSE);
    GstBus* bus = gst_element_get_bus(pipeline);
    gst_bus_add_watch(bus, ao_mensagem, loop);
    gst_object_unref(bus);

    if (gst_element_set_state(pipeline, GST_STATE_PLAYING) == GST_STATE_CHANGE_FAILURE) {
        g_printerr("Nao foi possivel iniciar o pipeline\n");
        return 1;
    }
    printf("Exibindo localmente e transmitindo %s para %s:%d (VP8/RTP/UDP) | perda %.1f%% | jitter 0-%d ms\n",
        cam ? "camera" : "video de teste", host, porta, perda, jitter);
    g_main_loop_run(loop);

    gst_element_set_state(pipeline, GST_STATE_NULL);
    gst_element_release_request_pad(tee, tee_local_pad);
    gst_element_release_request_pad(tee, tee_rede_pad);
    gst_object_unref(tee_local_pad);
    gst_object_unref(tee_rede_pad);
    gst_object_unref(pipeline);
    g_main_loop_unref(loop);
    return 0;
}

p='kernel/hda.c'
s=open(p,encoding='utf-8').read()
a=s.find('    /* root node: number of function groups */')
b=s.find('    if (!dac_nid || !pin_nid) return -1;')
assert a>0 and b>a
new='''    /* Scan node IDs directly: find a DAC (widget type 0) and the best output pin (type 4). */
    dac_nid = 0; pin_nid = 0;
    int best_pin_score = -1;
    for (int nid = 1; nid <= 40; nid++) {
        int caps = codec_cmd(nid, V_GET_PARAM, P_WIDGET_CAPS);
        if (caps < 0) continue;
        int type = (caps >> 20) & 0xF;
        if (type == 0 && !dac_nid) { /* audio output converter (DAC) */
            dac_nid = nid;
            int amp = codec_cmd(nid, V_GET_PARAM, P_OUT_AMP);
            out_amp_steps = (amp > 0) ? (amp & 0x7F) : 0;
        } else if (type == 4) { /* pin complex */
            int pc = codec_cmd(nid, V_GET_PARAM, P_PIN_CAPS);
            if (pc < 0 || !(pc & 0x10)) continue; /* not output capable */
            int cfg = codec_cmd(nid, V_GET_CONFIG, 0);
            int dev = (cfg >> 20) & 0xF;
            int score = 1;
            if (dev == 0) score = 4;       /* line out */
            else if (dev == 1) score = 3;  /* speaker */
            else if (dev == 2) score = 2;  /* headphone */
            else if (dev == 3) score = 0;  /* HDMI */
            if (score > best_pin_score) { best_pin_score = score; pin_nid = nid; }
        }
    }
'''
s=s[:a]+new+s[b:]
open(p,'w',encoding='utf-8',newline='\n').write(s)
print('ok')

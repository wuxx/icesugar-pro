YOSYS=yosys
NEXTPNR=nextpnr-ecp5
ECPPACK=ecppack
HDMICODE=DVI_3x3.v
HDMICODE=llhdmi.v vgatestsrc.v
ENCODER=TMDS_encoder.v

.PHONY: all
all: icesugar_pro_45f.bit

iCESugar_Pro_45F.ys: iCESugar_Pro_45F.v $(HDMICODE) $(ENCODER) clock.v OBUFDS.v
	chmod +x ysgen.sh
	./ysgen.sh iCESugar_Pro_45F.v  $(HDMICODE) $(ENCODER) clock.v \
		OBUFDS.v  > iCESugar_Pro_45F.ys
	echo "hierarchy -top iCESugar_Pro_45F" >> iCESugar_Pro_45F.ys
	echo "synth_ecp5 -json iCESugar_Pro_45F.json" >> iCESugar_Pro_45F.ys

iCESugar_Pro_45F.json: iCESugar_Pro_45F.ys
	$(YOSYS) -q iCESugar_Pro_45F.ys

icesugar_pro_45f.config: iCESugar_Pro_45F.json
	$(NEXTPNR) --45k --package CABGA256 --json iCESugar_Pro_45F.json --lpf icesugar_pro.lpf --textcfg icesugar_pro_45f.config

icesugar_pro_45f.bit: icesugar_pro_45f.config
	$(ECPPACK) --input icesugar_pro_45f.config --bit icesugar_pro_45f.bit
        
.PHONY: clean
clean:
	rm -f iCESugar_Pro_45F.ys iCESugar_Pro_45F.json icesugar_pro_45f.config icesugar_pro_45f.bit

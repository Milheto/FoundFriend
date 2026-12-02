
#include <GxEPD2_BW.h>
#include "mapa.h"

GxEPD2_290_T94_V2 modeloTela(10, 14, 15, 16);
GxEPD2_BW<GxEPD2_290_T94_V2, GxEPD2_290_T94_V2::HEIGHT> tela(modeloTela);

void setup() {
  tela.init();
  tela.setRotation(3);

  tela.fillScreen(GxEPD_WHITE);
  tela.drawBitmap(0, 0, mapa, 296, 128, GxEPD_BLACK);
  tela.display(true);
}

void loop() {
}
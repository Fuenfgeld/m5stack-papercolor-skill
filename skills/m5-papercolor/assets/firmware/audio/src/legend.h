// Button legend on the e-paper, refreshed without blocking so audio can be exercised
// while the panel refreshes (to observe any interaction: supply noise in the mic
// signal, clicks on the speaker, brown-out on battery).
#pragma once

namespace legend {

void begin();          // setAutoDisplay(false), epd_fastest
void startRefresh();   // draw + display(); returns after the SPI transfer
bool refreshing();
void poll();           // logs evt=refresh_done once the panel is idle again

}  // namespace legend

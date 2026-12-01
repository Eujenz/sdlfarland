/* link stub for the scenesdump target (text.c reports drawn text to the UI log that trace.c implements in the game) */
int g_uilog_on;
void uilog_text(int x, int y, int w, int h, const char *s, int len, int ui) { (void)x; (void)y; (void)w; (void)h; (void)s; (void)len; (void)ui; }

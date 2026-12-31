/* Sends a changed picture of a 256 colour mode to the card. Returns 1 if it did, 0 if there was
 * nothing to send, -1 if SDL has to show this mode. */
int vs3d_out_update(vga_emu_update_type *veut);
void vs3d_out_release(void);
/* The game has finished a picture that would fill the VGA memory. Returns 1 if it is shown, 0 if the
 * game has to copy it. It has to stay in place until the next one. */
int vs3d_out_picture(const unsigned char *picture, int width, int height);

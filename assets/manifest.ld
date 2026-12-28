/* Keep the DPI-aware manifest in resources.rc when MinGW also supplies one. */
SECTIONS { /DISCARD/ : { *default-manifest.o(.rsrc) } }
INSERT BEFORE .rsrc;

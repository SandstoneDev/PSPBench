# Import stubs for two functions of ARK's SystemCtrlForUser library, under our own names, so they do not
# clash with liblz4's LZ4_decompress_fast. Same NIDs as the CFW SDK (psp-cfw-sdk SystemCtrlForUser.S).
# Called only when sys_on.txt sits next to the EBOOT (t_matrix.c via codecs.c). Without ARK the stubs stay
# unlinked and a call returns an error code.
	.set noreorder

#include "pspimport.s"

	IMPORT_START "SystemCtrlForUser",0x40090000
	IMPORT_FUNC  "SystemCtrlForUser",0xF462EE55,ark_sctrlDeflateDecompress
	IMPORT_FUNC  "SystemCtrlForUser",0x16100529,ark_LZ4_decompress_fast

module loomrt/c64conv

go 1.27.4

// the converter library, kept outside loomrt (see README: C64 mode)
replace mc64convert => ../../../../mc64convert

require mc64convert v0.0.0-00010101000000-000000000000

require golang.org/x/image v0.48.0 // indirect

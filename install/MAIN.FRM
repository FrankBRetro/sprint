; SpIDE form
form main "Install SpriNT 1.0 Tyndrum" window 304 296 open=main_open close=main_close
label l1 8 6 288 16 "SpriNT gets a folder of its own."
label l2 8 24 288 16 "Your usual system stays as it is."
label l3 8 50 56 16 "Folder:"
edit folder 72 50 176 16 "" max=40 change=folder_change
button pick 256 48 40 20 "..." click=pick_click
label room 8 74 288 16 ""
check image 8 94 184 16 "Disk for long names:" click=folder_change
spin megs 200 92 56 18 "2 200 1" change=folder_change
label l4 264 94 24 16 "MB"
check ramdisk 8 114 288 16 "RAM disk" click=folder_change
check xgdos 8 134 288 16 "XGDOS and its outline fonts" click=folder_change
label l6 8 162 80 16 "At start:"
combo how 88 160 208 18 "Ask me\nSpriNT (Shift: usual)\nUsual (Shift: SpriNT)"
label l7 8 184 80 16 "Starts on:"
combo boot 88 182 64 18 "C:" change=boot_change
button autos 168 182 128 18 "From AUTO..." click=autos_click
progress bar 8 208 288 14 "0 1000"
label what 8 232 288 16 ""
button go 16 262 112 24 "Install" default click=go_click
button quit 176 262 112 24 "Quit" cancel click=quit_click

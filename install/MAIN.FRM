; SpIDE form
form main "Install SpriNT 1.0 Tyndrum" window 304 300 open=main_open close=main_close
image sprinter 8 6 40 40 "SPRINTER.IMG\nSPRMED.IMG\nSPRLOW.IMG\nSPRMONO.IMG"
label l1 56 8 240 16 "SpriNT gets its own folder."
label l2 56 26 240 16 "Your system stays as it is."
label l3 8 58 56 16 "Folder:"
edit folder 72 58 168 16 "" max=40 change=folder_change
button pick 260 56 32 20 "..." click=pick_click
label room 8 82 288 16 ""
check image 8 106 184 16 "Disk for long names:" click=folder_change
spin megs 208 104 56 18 "2 200 1" change=folder_change
label l4 272 106 24 16 "MB"
check ramdisk 8 126 288 16 "RAM disk" click=folder_change
check xgdos 8 146 288 16 "XGDOS and its outline fonts" click=folder_change
label l6 8 176 80 16 "At start:"
combo how 96 174 200 18 "Ask me\nSpriNT (Shift: usual)\nUsual (Shift: SpriNT)"
label l7 8 204 80 16 "Starts on:"
combo boot 96 202 64 18 "C:" change=boot_change
button autos 180 200 112 22 "From AUTO..." click=autos_click
progress bar 8 234 288 14 "0 1000"
button go 12 262 128 24 "Install" default click=go_click
button quit 164 262 128 24 "Quit" cancel click=quit_click

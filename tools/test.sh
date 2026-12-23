# test.sh - all of SpriNT's tests, for MShell (MSH) on a test drive.
# Copied to C:\ by tools/hatari.sh.  Start it with:  . c:/test.sh
# The results are in C:\SPRTEST.LOG, E2TOOL.LOG and LS.LOG.
cd c:/
echo "1 of 3: long names on drive E:"
ls -l e:/ > ls.log
ls -l "e:/A folder with long names" >> ls.log
echo "2 of 3: the image tool (about a minute)"
rm -f test2.img
./e2tool.ttp test2.img test > e2tool.log
tail -n 8 e2tool.log
echo "3 of 3: sprtest (about three minutes)"
./sprtest.ttp > sprtest.log
tail -n 3 sprtest.log
echo "Finished."

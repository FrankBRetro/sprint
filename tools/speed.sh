# speed.sh - only the image tool's test with its speeds, for MShell on a test
# drive.  Start it with:  . c:/speed.sh     The results are in C:\E2TOOL.LOG.
cd c:/
rm -f test2.img
echo "Testing the image tool (under a minute)"
./e2tool.ttp test2.img test > e2tool.log
tail -n 8 e2tool.log
echo "Finished."

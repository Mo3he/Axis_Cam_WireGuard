package main

import (
	"encoding/base64"
	"net"
	"strconv"
	"testing"
)

// A ListenPort that is taken must always be an error, not a tunnel on some
// other port. That happened in some of the starts, so this tries often.
func TestBusyListenPortIsAlwaysAnError(t *testing.T) {
	busy, err := net.ListenUDP("udp4", &net.UDPAddr{})
	if err != nil {
		t.Fatal(err)
	}
	defer busy.Close()
	key := base64.StdEncoding.EncodeToString(append([]byte{8}, make([]byte, 31)...))
	cfg := &Config{
		PrivateKey: key, PeerPubKey: key, Endpoint: "127.0.0.1:9", ClientIP: "10.66.0.2/32", AllowedIPs: "10.66.0.0/24",
		ListenPort: strconv.Itoa(busy.LocalAddr().(*net.UDPAddr).Port),
	}
	wrong := 0
	const tries = 2000
	for range tries {
		if tun, err := startTunnel(cfg); err == nil {
			wrong++
			tun.close()
		}
	}
	if wrong > 0 {
		t.Fatalf("%d of %d starts on a busy port were reported as up", wrong, tries)
	}
}

# newest.py is what the tools and the setup agree on about the newest build. Each release on GitHub holds the setup, a small text file that says which build it carries, and that file's signature. Every setup, however old, asks for the newest release's text file, and if the build in it is newer than its own, it fetches that setup and hands over to it (installer/fear_access.iss, "The newest build").
#
# The signature is Inno Setup's own kind (.issig), made with ISSigTool, which comes with Inno Setup. The public key is in the repository and in every setup. The private key is in neither: whoever makes the releases keeps it, and a build signed with any other key is never fetched by the setups already out there. The tests make a key of their own.
#
# Not run by itself; make_installer.py, release_setup.py, test_installer.py and walk_wizard.py use it.

import hashlib
import http.server
import os
import re
import shutil
import subprocess
import threading
import time

# As in installer/fear_access.iss.
REPOSITORY = "matalvernaz/fear-access"
ADDRESS = f"https://github.com/{REPOSITORY}/releases/latest/download/"
DESCRIPTION = "fear_access_latest.txt"
SIGNATURE = DESCRIPTION + ".issig"
SETUP = "fear_access_setup.exe"
# What the setup carries and how it was checked, for people to read. The setup never asks for it.
SETUP_TEXT = "fear_access_setup.txt"

CHECKOUT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
PUBLIC_KEY = os.path.join(CHECKOUT, "installer", "setup_update.ispublickey")
TEST_KEY = "setup_test"


def sha256(path):
	digest = hashlib.sha256()
	with open(path, "rb") as source:
		for block in iter(lambda: source.read(1 << 20), b""):
			digest.update(block)
	return digest.hexdigest()


def find_inno(program):
	# A program of Inno Setup's: beside the compiler named in the ISCC environment variable, on the PATH, or in Inno Setup's usual folders.
	folders = [os.path.dirname(os.environ.get("ISCC", "")), os.path.dirname(shutil.which(program) or "")]
	for root in (os.environ.get("LOCALAPPDATA", "") + "\\Programs", os.environ.get("ProgramFiles(x86)", ""), os.environ.get("ProgramFiles", "")):
		folders.append(os.path.join(root, "Inno Setup 6"))
	for folder in folders:
		if folder and os.path.isfile(os.path.join(folder, program)):
			return os.path.join(folder, program)
	raise SystemExit(f"Inno Setup's {program} wasn't found. Install it with: winget install -e --id JRSoftware.InnoSetup")


def key_tool(*arguments):
	result = subprocess.run([find_inno("ISSigTool.exe"), "--quiet"] + list(arguments), capture_output=True, text=True, errors="replace", creationflags=0x08000000)
	return result.returncode, " ".join((result.stdout + " " + result.stderr).split())


def test_key(folder):
	# The tests' own key pair in a folder, made the first time. Returns the private and the public key file.
	private, public = (os.path.join(folder, TEST_KEY + end) for end in (".isprivatekey", ".ispublickey"))
	if not os.path.isfile(private):
		code, words = key_tool(f"--key-file={private}", "generate-private-key")
		if code != 0:
			raise SystemExit(f"The tests' key couldn't be made: {words}")
	if not os.path.isfile(public):
		code, words = key_tool(f"--key-file={private}", "export-public-key", public)
		if code != 0:
			raise SystemExit(f"The tests' public key couldn't be made: {words}")
	return private, public


def sign(path, private_key):
	code, words = key_tool(f"--key-file={private_key}", "--allow-overwrite", "sign", path)
	if code != 0 or not os.path.isfile(path + ".issig"):
		raise SystemExit(f"{path} couldn't be signed: {words}")


def signed_with(path, public_key):
	# Whether a file's signature is there and right for a public key.
	return key_tool(f"--key-file={public_key}", "verify", path)[0] == 0


def describe(setup, version, number, commit, date, folder):
	# Writes the text file that tells older setups about a setup, and returns its path. Plain ASCII, since setups read it as bytes.
	path = os.path.join(folder, DESCRIPTION)
	lines = [f"version={version}", f"build={number}", f"commit={commit}", f"date={date}", f"size={os.path.getsize(setup)}", f"sha256={sha256(setup)}"]
	with open(path, "w", encoding="ascii", newline="\r\n") as target:
		target.write("\n".join(lines) + "\n")
	return path


class StandInServer:
	# Stands in for GitHub in the tests, on this computer only. It serves a folder, and a few names in front of a path make it misbehave: silent/ takes the call and never answers, elsewhere/ sends the caller on to a second address as GitHub does, slow-<number>/ sends big files at about that many kilobytes a second, in small pieces as a slow line would (a wizard that is fetching answers a screen reader only between two pieces), and cut/ breaks big files off half way.
	def __init__(self, folder):
		self.folder = os.path.abspath(folder)
		self.asked = []
		self.done = threading.Event()
		self.servers = []
		for _index in range(2):
			server = http.server.ThreadingHTTPServer(("127.0.0.1", 0), self.handler())
			server.daemon_threads = True
			threading.Thread(target=server.serve_forever, daemon=True).start()
			self.servers.append(server)

	def address(self, path="", second=False):
		return f"http://127.0.0.1:{self.servers[1 if second else 0].server_address[1]}/{path}"

	def close(self):
		self.done.set()
		for server in self.servers:
			server.shutdown()
			server.server_close()

	def handler(outer):
		class Handler(http.server.BaseHTTPRequestHandler):
			def log_message(self, *_arguments):
				pass

			def do_GET(self):
				outer.asked.append(self.path)
				path = self.path.lstrip("/")
				if path.startswith("silent/"):
					outer.done.wait(120)
					return
				if path.startswith("elsewhere/"):
					self.send_response(302)
					self.send_header("Location", outer.address(path[len("elsewhere/"):], second=True))
					self.send_header("Content-Length", "0")
					self.end_headers()
					return
				way = re.match(r"(slow-(\d+)|cut)/", path)
				path = path[way.end():] if way else path
				full = os.path.join(outer.folder, *path.split("/"))
				if ".." in path or not os.path.isfile(full):
					self.send_error(404)
					return
				with open(full, "rb") as source:
					data = source.read()
				self.send_response(200)
				self.send_header("Content-Type", "application/octet-stream")
				self.send_header("Content-Length", str(len(data)))
				self.end_headers()
				big = way is not None and len(data) > 100000
				cut = big and way.group(1) == "cut"
				if cut:
					data = data[:len(data) // 2]
				rate = int(way.group(2)) * 1000 if big and not cut else None
				step = max(1000, rate // 50) if rate else 65536
				begun = time.monotonic()
				try:
					for at in range(0, len(data), step):
						self.wfile.write(data[at:at + step])
						if rate:
							# By the clock, not by a fixed sleep: Windows' sleeps are longer than asked for.
							time.sleep(max(0, (at + step) / rate - (time.monotonic() - begun)))
					if cut:
						self.wfile.flush()
						self.connection.close()
				except OSError:
					pass
		return Handler

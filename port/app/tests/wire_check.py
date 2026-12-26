"""What multi_wire_check.py and remote_wire_check.py have in common: upstream's descriptor against the .proto, numbers and
texts made at random, and the talk with the C."""
import argparse, base64, random, re, subprocess, sys
from google.protobuf import descriptor_pb2
from grpc_tools import protoc

R = random.Random(50)
COURSES = ["Easy", "Normal", "Hard", "Oni", "Edit"]


def start():
    p = argparse.ArgumentParser()
    p.add_argument("cs"), p.add_argument("proto"), p.add_argument("out"), p.add_argument("test", nargs="?")
    p.add_argument("--vectors", action="store_true"), p.add_argument("--rounds", type=int, default=20000)
    a = p.parse_args()

    folder, name = a.proto.rsplit("/", 1)
    assert protoc.main(["", "-I" + folder, "--python_out=" + a.out, "--descriptor_set_out=" + a.out + "/set", a.proto]) == 0
    sys.path.insert(0, a.out)
    pb = __import__(name.replace(".proto", "_pb2"))

    blob = open(a.cs, encoding="utf-8-sig").read().split("FromBase64String(", 1)[1].split("));", 1)[0]
    theirs = descriptor_pb2.FileDescriptorProto.FromString(base64.b64decode("".join(re.findall(r'"([A-Za-z0-9+/=]*)"', blob))))
    ours = descriptor_pb2.FileDescriptorSet.FromString(open(a.out + "/set", "rb").read()).file[0]
    for f in theirs, ours:
        f.ClearField("name"), f.ClearField("options"), f.ClearField("source_code_info")
        for m in f.message_type:
            for x in m.field: x.ClearField("json_name")
    assert theirs == ours, "the .proto is not upstream's descriptor"
    return a, pb


def number(): return R.choice([0, 0, 1, 2, 127, 128, 300, 10000, 1005500, 2**31 - 1, -1, -2**31, R.randrange(-2**31, 2**31)])
def long(): return R.choice([0, 1, 1766620800000, 2**63 - 1, -1, -2**63, R.randrange(2**62)])
def flag(): return R.random() < .5
def text(most, alphabet="abc 0123かっちゃん太鼓🥁é"):
    s = "".join(R.choice(alphabet) for _ in range(R.randrange(most)))
    while len(s.encode()) >= most: s = s[:-1]
    return s
def hexid(): return "".join(R.choice("0123456789abcdef") for _ in range(32)) if R.random() < .8 else ""


def talk(a, said, told, line, client):
    """`said()` gives what the test is asked to write, that in C, and protobuf's message; `told()` a message for it to
    read, and `line(message)` what it has to print of it."""
    asked, wanted, sent = [], [], []
    for _ in range(a.rounds):
        ask, _, m = said()
        asked.append(ask), wanted.append(m.SerializeToString().hex()), sent.append(m)
        m = told()
        asked.append("R" + m.SerializeToString().hex()), wanted.append(line(m)), sent.append(None)
    got = subprocess.run([a.test, "talk"], input="\n".join(asked) + "\n", capture_output=True, text=True, check=True).stdout.split("\n")[:-1]
    assert len(got) == len(wanted), (len(got), len(wanted))
    wrong = [i for i in range(len(got)) if got[i] != wanted[i] or (sent[i] is not None and client.FromString(bytes.fromhex(got[i])) != sent[i])]
    for i in wrong[:3]: print("asked  %s\ngot    %s\nwanted %s" % (asked[i], got[i], wanted[i]))
    print("the descriptor is upstream's; %d messages each way, %d wrong" % (a.rounds, len(wrong)))
    sys.exit(bool(wrong))

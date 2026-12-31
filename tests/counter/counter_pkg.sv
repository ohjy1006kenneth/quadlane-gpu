// A small UVM test for counter. tests/README.md explains the parts.
package counter_pkg;

  import uvm_pkg::*;
  `include "uvm_macros.svh"

  localparam int WIDTH = 4;
  typedef virtual counter_if #(WIDTH) vif_t;

  // Item: what happens in one clock cycle.
  class counter_item extends uvm_sequence_item;
    rand bit        rst_n;
    rand bit        enable;
    bit [WIDTH-1:0] count;  // filled in by the monitor

    // Mostly count, sometimes pause, and reset about once every 50 cycles.
    constraint mostly_counting {
      rst_n  dist {0 := 1, 1 := 49};
      enable dist {0 := 1, 1 := 3};
    }

    `uvm_object_utils(counter_item)

    function new(string name = "counter_item");
      super.new(name);
    endfunction
  endclass

  // Sequence: the list of items to send. Starts with a reset, then random.
  class counter_sequence extends uvm_sequence #(counter_item);
    int cycles = 500;

    `uvm_object_utils(counter_sequence)

    function new(string name = "counter_sequence");
      super.new(name);
    endfunction

    task body();
      send(.force_reset(1));
      repeat (cycles) send(.force_reset(0));
    endtask

    task send(bit force_reset);
      req = counter_item::type_id::create("req");
      start_item(req);  // waits until the driver is ready
      if (!req.randomize()) `uvm_fatal("RANDOMIZE", "No values fit the constraints")
      if (force_reset) req.rst_n = 0;
      finish_item(req);
    endtask
  endclass

  // Driver: turns each item into signals on the counter's inputs.
  class counter_driver extends uvm_driver #(counter_item);
    vif_t vif;

    `uvm_component_utils(counter_driver)

    function new(string name, uvm_component parent);
      super.new(name, parent);
    endfunction

    function void build_phase(uvm_phase phase);
      super.build_phase(phase);
      if (!uvm_config_db#(vif_t)::get(this, "", "vif", vif))
        `uvm_fatal("NOVIF", "The driver was not given an interface")
    endfunction

    task run_phase(uvm_phase phase);
      forever begin
        seq_item_port.get_next_item(req);
        @(vif.drive_cb);
        vif.drive_cb.rst_n  <= req.rst_n;
        vif.drive_cb.enable <= req.enable;
        seq_item_port.item_done();
      end
    endtask
  endclass

  // Monitor: watches the signals every cycle and reports what it saw.
  class counter_monitor extends uvm_monitor;
    vif_t vif;
    uvm_analysis_port #(counter_item) seen;

    `uvm_component_utils(counter_monitor)

    function new(string name, uvm_component parent);
      super.new(name, parent);
      seen = new("seen", this);
    endfunction

    function void build_phase(uvm_phase phase);
      super.build_phase(phase);
      if (!uvm_config_db#(vif_t)::get(this, "", "vif", vif))
        `uvm_fatal("NOVIF", "The monitor was not given an interface")
    endfunction

    task run_phase(uvm_phase phase);
      counter_item item;
      forever begin
        @(vif.monitor_cb);
        item = counter_item::type_id::create("item");
        item.rst_n  = vif.monitor_cb.rst_n;
        item.enable = vif.monitor_cb.enable;
        item.count  = vif.monitor_cb.count;
        seen.write(item);
      end
    endtask
  endclass

  // Scoreboard: works out the right answer itself and compares.
  class counter_scoreboard extends uvm_scoreboard;
    uvm_analysis_imp #(counter_item, counter_scoreboard) seen;
    bit [WIDTH-1:0] expected;
    bit             was_reset;  // the count is unknown until the first reset
    int             checks;

    `uvm_component_utils(counter_scoreboard)

    function new(string name, uvm_component parent);
      super.new(name, parent);
      seen = new("seen", this);
    endfunction

    // Runs once per clock cycle, each time the monitor reports an item.
    function void write(counter_item item);
      if (was_reset) begin
        checks++;
        if (item.count != expected)
          `uvm_error("MISMATCH", $sformatf("count is %0d, expected %0d", item.count, expected))
      end

      if (!item.rst_n) begin
        expected  = 0;
        was_reset = 1;
      end else if (item.enable) begin
        expected++;
      end
    endfunction

    // A test that compared nothing must not pass.
    function void check_phase(uvm_phase phase);
      super.check_phase(phase);
      if (checks == 0) `uvm_error("NOCHECKS", "The scoreboard compared nothing")
      else `uvm_info("CHECKS", $sformatf("Compared %0d cycles", checks), UVM_LOW)
    endfunction
  endclass

  // Test: builds the parts, connects them and starts the sequence.
  class counter_test extends uvm_test;
    uvm_sequencer #(counter_item) sequencer;
    counter_driver                driver;
    counter_monitor               monitor;
    counter_scoreboard            scoreboard;

    `uvm_component_utils(counter_test)

    function new(string name, uvm_component parent);
      super.new(name, parent);
    endfunction

    function void build_phase(uvm_phase phase);
      super.build_phase(phase);
      sequencer  = uvm_sequencer#(counter_item)::type_id::create("sequencer", this);
      driver     = counter_driver::type_id::create("driver", this);
      monitor    = counter_monitor::type_id::create("monitor", this);
      scoreboard = counter_scoreboard::type_id::create("scoreboard", this);
    endfunction

    function void connect_phase(uvm_phase phase);
      super.connect_phase(phase);
      driver.seq_item_port.connect(sequencer.seq_item_export);
      monitor.seen.connect(scoreboard.seen);
    endfunction

    // The simulation runs until every raised objection is dropped.
    task run_phase(uvm_phase phase);
      counter_sequence seq = counter_sequence::type_id::create("seq");
      phase.raise_objection(this);
      seq.start(sequencer);
      #50;  // let the last items reach the scoreboard
      phase.drop_objection(this);
    endtask
  endclass

endpackage

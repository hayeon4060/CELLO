package com.varion.cello.mes.master;

import java.util.List;

import org.springframework.web.bind.annotation.GetMapping;
import org.springframework.web.bind.annotation.PathVariable;
import org.springframework.web.bind.annotation.PostMapping;
import org.springframework.web.bind.annotation.PutMapping;
import org.springframework.web.bind.annotation.RequestBody;
import org.springframework.web.bind.annotation.RequestHeader;
import org.springframework.web.bind.annotation.RequestMapping;
import org.springframework.web.bind.annotation.RequestParam;
import org.springframework.web.bind.annotation.RestController;

@RestController
@RequestMapping("/api/master")
public class MasterController {

	private final MasterCatalog catalog;

	public MasterController(MasterCatalog catalog) {
		this.catalog = catalog;
	}

	/** 기준정보 화면의 저장: 바뀐 항목을 한 번에. 전부 저장되거나 하나도 저장되지 않는다. */
	@PutMapping
	public MasterCatalog.SaveResult updateAll(@RequestBody MasterCatalog.Changes value,
			@RequestHeader(value = "X-User", required = false) String user) {
		return catalog.updateAll(value, user);
	}

	@GetMapping("/models")
	public List<MasterCatalog.Model> models() {
		return catalog.models();
	}

	@GetMapping("/models/{model}")
	public MasterCatalog.Model model(@PathVariable String model) {
		return catalog.model(model);
	}

	@PostMapping("/models")
	public Object createModel(@RequestBody MasterCatalog.Model model,
			@RequestParam(defaultValue = "false") boolean dryRun,
			@RequestHeader(value = "X-User", required = false) String user) {
		return catalog.createModel(model, dryRun, user);
	}

	@PutMapping("/models/{model}")
	public Object updateModel(@PathVariable String model, @RequestBody MasterCatalog.Model value,
			@RequestParam(defaultValue = "false") boolean dryRun,
			@RequestHeader(value = "X-User", required = false) String user) {
		return catalog.updateModel(model, value, dryRun, user);
	}

	@GetMapping("/options")
	public List<String> options() {
		return catalog.options();
	}

	@GetMapping("/std-times")
	public MasterCatalog.StdTimes stdTimes() {
		return catalog.stdTimes();
	}

	@PutMapping("/std-times")
	public Object updateStdTimes(@RequestBody MasterCatalog.StdTimes value,
			@RequestParam(defaultValue = "false") boolean dryRun,
			@RequestHeader(value = "X-User", required = false) String user) {
		return catalog.updateStdTimes(value, dryRun, user);
	}

	@GetMapping("/cell-types")
	public List<MasterCatalog.CellType> cellTypes() {
		return catalog.cellTypes();
	}

	@PutMapping("/cell-types")
	public Object updateCellTypes(@RequestBody List<MasterCatalog.CellType> value,
			@RequestParam(defaultValue = "false") boolean dryRun,
			@RequestHeader(value = "X-User", required = false) String user) {
		return catalog.updateCellTypes(value, dryRun, user);
	}

	@GetMapping("/operation")
	public MasterCatalog.Operation operation() {
		return catalog.operation();
	}

	@PutMapping("/operation")
	public Object updateOperation(@RequestBody MasterCatalog.Operation value,
			@RequestParam(defaultValue = "false") boolean dryRun,
			@RequestHeader(value = "X-User", required = false) String user) {
		return catalog.updateOperation(value, dryRun, user);
	}

	@GetMapping("/version")
	public MasterCatalog.Version version() {
		return catalog.version();
	}
}
